use std::{
    collections::{HashMap, HashSet},
    env,
    ffi::CString,
    os::unix::net::UnixStream as StdUnixStream,
    time::Duration,
};

use anyhow::{Context, Result, anyhow};
use ashell_services::xdg_icons::{self, IconFile};
use niri_ipc::{
    Action, Event, Reply, Request, WorkspaceReferenceArg,
    state::{EventStreamState, EventStreamStatePart},
};
use serde::Serialize;
use tokio::{
    io::{AsyncBufReadExt, AsyncWriteExt, BufReader},
    net::UnixStream,
};

use crate::EventFn;

const RECONNECT_DELAY: Duration = Duration::from_secs(1);

#[derive(Serialize)]
struct Workspaces {
    #[serde(rename = "type")]
    kind: &'static str,
    items: Vec<Workspace>,
}

#[derive(Serialize)]
struct WorkspaceIcon {
    path: String,
    symbolic: bool,
}

#[derive(Serialize)]
struct Workspace {
    id: u64,
    name: String,
    output: String,
    active: bool,
    urgent: bool,
    icons: Vec<WorkspaceIcon>,
}

pub async fn run(cb: EventFn) {
    if socket_path().is_none() {
        log::info!("niri socket not found, compositor module idle");
        return;
    }

    xdg_icons::warm_cache_async().await;

    loop {
        if let Err(err) = listen(cb).await {
            log::warn!("niri event stream: {err:#}");
        }
        tokio::time::sleep(RECONNECT_DELAY).await;
    }
}

async fn listen(cb: EventFn) -> Result<()> {
    let mut stream = connect().await?;

    let mut request = serde_json::to_string(&Request::EventStream)?;
    request.push('\n');
    stream.write_all(request.as_bytes()).await?;
    stream.flush().await?;

    let mut reader = BufReader::new(stream);
    let mut line = String::new();
    reader.read_line(&mut line).await?;

    let reply: Reply = serde_json::from_str(&line).context("invalid event stream handshake")?;
    if let Err(err) = reply {
        return Err(anyhow!("niri refused the event stream: {err}"));
    }

    reader.get_mut().shutdown().await.ok();

    let mut state = EventStreamState::default();

    loop {
        line.clear();
        if reader.read_line(&mut line).await? == 0 {
            return Err(anyhow!("event stream closed"));
        }

        let event: Event = match serde_json::from_str(&line) {
            Ok(event) => event,
            Err(err) => {
                log::debug!("unsupported niri event: {err}");
                continue;
            }
        };

        let changed = matches!(
            event,
            Event::WorkspacesChanged { .. }
                | Event::WorkspaceActivated { .. }
                | Event::WorkspaceUrgencyChanged { .. }
                | Event::WindowsChanged { .. }
                | Event::WindowOpenedOrChanged { .. }
                | Event::WindowClosed { .. }
                | Event::WindowLayoutsChanged { .. }
        );
        state.apply(event);

        if changed {
            emit(cb, &state);
        }
    }
}

pub async fn focus_workspace(id: u64) -> Result<()> {
    let mut stream = connect().await?;
    let request = Request::Action(Action::FocusWorkspace {
        reference: WorkspaceReferenceArg::Id(id),
    });

    let mut json = serde_json::to_string(&request)?;
    json.push('\n');
    stream.write_all(json.as_bytes()).await?;
    stream.flush().await?;

    let mut reader = BufReader::new(stream);
    let mut line = String::new();
    reader.read_line(&mut line).await?;

    let reply: Reply = serde_json::from_str(&line)?;
    reply
        .map(|_| ())
        .map_err(|err| anyhow!("niri rejected the action: {err}"))
}

fn emit(cb: EventFn, state: &EventStreamState) {
    let mut workspaces: Vec<&niri_ipc::Workspace> = state.workspaces.workspaces.values().collect();
    workspaces
        .sort_by_key(|workspace| (workspace.output.clone().unwrap_or_default(), workspace.idx));

    let mut windows_by_workspace: HashMap<u64, Vec<&niri_ipc::Window>> = HashMap::new();
    for window in state.windows.windows.values() {
        if let Some(workspace_id) = window.workspace_id {
            windows_by_workspace
                .entry(workspace_id)
                .or_default()
                .push(window);
        }
    }

    let message = Workspaces {
        kind: "workspaces",
        items: workspaces
            .into_iter()
            .map(|workspace| {
                let mut windows = windows_by_workspace
                    .remove(&workspace.id)
                    .unwrap_or_default();
                windows.sort_by_key(|window| (window.layout.pos_in_scrolling_layout, window.id));

                let mut seen = HashSet::new();
                let mut icons = Vec::new();
                for window in windows {
                    let Some(app_id) = window.app_id.as_deref() else {
                        continue;
                    };
                    let key = app_id.to_lowercase();
                    if key.is_empty() || !seen.insert(key.clone()) {
                        continue;
                    }
                    let icon = match xdg_icons::get_icon_from_name(&key) {
                        Some(file) => {
                            let symbolic = file.is_symbolic();
                            let path = match file {
                                IconFile::Image(path) | IconFile::Svg(path) => {
                                    path.to_string_lossy().into_owned()
                                }
                            };
                            WorkspaceIcon { path, symbolic }
                        }
                        None => WorkspaceIcon {
                            path: String::new(),
                            symbolic: false,
                        },
                    };
                    icons.push(icon);
                }

                Workspace {
                    id: workspace.id,
                    name: workspace
                        .name
                        .clone()
                        .unwrap_or_else(|| workspace.idx.to_string()),
                    output: workspace.output.clone().unwrap_or_default(),
                    active: workspace.is_active,
                    urgent: workspace.is_urgent,
                    icons,
                }
            })
            .collect(),
    };

    let Ok(json) = serde_json::to_string(&message) else {
        return;
    };
    let Ok(json) = CString::new(json) else {
        return;
    };
    cb(json.as_ptr());
}

fn socket_path() -> Option<String> {
    env::var("NIRI_SOCKET").ok()
}

async fn connect() -> Result<UnixStream> {
    let path = socket_path().ok_or_else(|| anyhow!("NIRI_SOCKET is not set"))?;
    let stream = StdUnixStream::connect(path)?;
    stream.set_nonblocking(true)?;
    UnixStream::from_std(stream).context("failed to use the niri socket")
}
