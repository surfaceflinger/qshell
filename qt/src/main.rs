use std::{
    ffi::{CStr, CString, c_char, c_int},
    os::unix::ffi::OsStrExt,
    sync::OnceLock,
};

use tokio::runtime::Runtime;

mod audio;
mod bluetooth;
mod brightness;
mod compositor;
mod config;
mod ipc;
mod mpris;
mod network;
mod notifications;
mod privacy;
mod system;
mod tray;
mod weather;

type EventFn = extern "C" fn(*const c_char);

static RUNTIME: OnceLock<Runtime> = OnceLock::new();

pub(crate) fn runtime() -> &'static Runtime {
    RUNTIME.get_or_init(|| Runtime::new().expect("failed to start the async runtime"))
}

#[unsafe(no_mangle)]
pub extern "C" fn ashell_qt_config_json() -> *const c_char {
    config::json().as_ptr()
}

#[unsafe(no_mangle)]
pub extern "C" fn ashell_qt_core_start(cb: EventFn) {
    runtime().spawn(compositor::run(cb));
    runtime().spawn(audio::run(cb));
    runtime().spawn(system::run_airplane(cb));
    runtime().spawn(system::run_idle(cb));
    runtime().spawn(system::run_power(cb));
    runtime().spawn(network::run(cb));
    runtime().spawn(bluetooth::run(cb));
    runtime().spawn(privacy::run(cb));
    runtime().spawn(brightness::run(cb));
    runtime().spawn(mpris::run(cb));
    runtime().spawn(notifications::run(cb));
    runtime().spawn(tray::run(cb));
    runtime().spawn(weather::run(cb));
    runtime().spawn(config::watch(cb));
    runtime().spawn(ipc::serve(cb));
}

#[unsafe(no_mangle)]
pub extern "C" fn ashell_qt_set_wifi(on: bool) {
    network::set_wifi(on);
}

#[unsafe(no_mangle)]
pub extern "C" fn ashell_qt_scan_wifi() {
    network::scan();
}

#[unsafe(no_mangle)]
pub extern "C" fn ashell_qt_connect_wifi(ssid: *const c_char, password: *const c_char) {
    if let Some(ssid) = c_string(ssid) {
        network::connect(ssid, c_string(password).map(str::to_owned));
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn ashell_qt_disconnect_wifi(ssid: *const c_char) {
    if let Some(ssid) = c_string(ssid) {
        network::disconnect(ssid);
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn ashell_qt_forget_wifi(ssid: *const c_char) {
    if let Some(ssid) = c_string(ssid) {
        network::forget(ssid);
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn ashell_qt_toggle_vpn(name: *const c_char) {
    if let Some(name) = c_string(name) {
        network::toggle_vpn(name);
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn ashell_qt_reply_wifi_password(id: u64, password: *const c_char, cancel: bool) {
    let password = if cancel {
        None
    } else {
        c_string(password).map(str::to_owned)
    };
    network::reply_password(id, password);
}

#[unsafe(no_mangle)]
pub extern "C" fn ashell_qt_set_bluetooth(on: bool) {
    bluetooth::set_powered(on);
}

#[unsafe(no_mangle)]
pub extern "C" fn ashell_qt_scan_bluetooth() {
    bluetooth::scan();
}

#[unsafe(no_mangle)]
pub extern "C" fn ashell_qt_connect_bluetooth(path: *const c_char) {
    if let Some(path) = c_string(path) {
        bluetooth::connect(path);
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn ashell_qt_forget_bluetooth(path: *const c_char) {
    if let Some(path) = c_string(path) {
        bluetooth::forget(path);
    }
}

fn c_string<'a>(ptr: *const c_char) -> Option<&'a str> {
    if ptr.is_null() {
        return None;
    }
    unsafe { CStr::from_ptr(ptr) }.to_str().ok()
}

#[unsafe(no_mangle)]
pub extern "C" fn ashell_qt_set_airplane(on: bool) {
    system::set_airplane(on);
}

#[unsafe(no_mangle)]
pub extern "C" fn ashell_qt_set_idle_inhibitor(on: bool) {
    system::set_idle(on);
}

#[unsafe(no_mangle)]
pub extern "C" fn ashell_qt_set_power_profile(profile: u8) {
    system::set_power_profile(profile);
}

#[unsafe(no_mangle)]
pub extern "C" fn ashell_qt_set_brightness(value: u32) {
    runtime().spawn(brightness::set(value));
}

#[unsafe(no_mangle)]
pub extern "C" fn ashell_qt_toggle_charge_limit() {
    system::toggle_charge_limit();
}

#[unsafe(no_mangle)]
pub extern "C" fn ashell_qt_activate_workspace(id: u64) {
    runtime().spawn(async move {
        if let Err(err) = compositor::focus_workspace(id).await {
            log::warn!("focus workspace {id}: {err:#}");
        }
    });
}

#[unsafe(no_mangle)]
pub extern "C" fn ashell_qt_set_sink_volume(percent: u32) {
    audio::set_sink_volume(percent);
}

#[unsafe(no_mangle)]
pub extern "C" fn ashell_qt_set_sink_mute(mute: bool) {
    audio::set_sink_mute(mute);
}

#[unsafe(no_mangle)]
pub extern "C" fn ashell_qt_set_source_volume(percent: u32) {
    audio::set_source_volume(percent);
}

#[unsafe(no_mangle)]
pub extern "C" fn ashell_qt_set_source_mute(mute: bool) {
    audio::set_source_mute(mute);
}

#[unsafe(no_mangle)]
pub extern "C" fn ashell_qt_media_play_pause(service: *const c_char) {
    if let Some(service) = c_string(service) {
        mpris::play_pause(service.to_owned());
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn ashell_qt_media_next(service: *const c_char) {
    if let Some(service) = c_string(service) {
        mpris::next(service.to_owned());
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn ashell_qt_media_previous(service: *const c_char) {
    if let Some(service) = c_string(service) {
        mpris::previous(service.to_owned());
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn ashell_qt_media_set_volume(service: *const c_char, percent: u32) {
    if let Some(service) = c_string(service) {
        mpris::set_volume(service.to_owned(), percent.min(100) as u8);
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn ashell_qt_media_raise(service: *const c_char) {
    if let Some(service) = c_string(service) {
        mpris::raise(service.to_owned());
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn ashell_qt_tray_activate(name: *const c_char) {
    if let Some(name) = c_string(name) {
        tray::activate(name.to_owned());
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn ashell_qt_tray_menu(name: *const c_char, id: i32) {
    if let Some(name) = c_string(name) {
        tray::menu(name.to_owned(), id);
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn ashell_qt_notification_invoke(id: u32, revision: u64, action: *const c_char) {
    notifications::invoke(id, revision, c_string(action).map(str::to_owned));
}

#[unsafe(no_mangle)]
pub extern "C" fn ashell_qt_notification_dismiss(id: u32, revision: u64) {
    notifications::invoke(id, revision, None);
}

#[unsafe(no_mangle)]
pub extern "C" fn ashell_qt_notifications_dismiss_all() {
    notifications::dismiss_all();
}

#[unsafe(no_mangle)]
pub extern "C" fn ashell_qt_notifications_dismiss_app(app: *const c_char) {
    if let Some(app) = c_string(app) {
        notifications::dismiss_app(app.to_owned());
    }
}

unsafe extern "C" {
    fn ashell_qt_run(argc: c_int, argv: *mut *mut c_char) -> c_int;
}

fn main() {
    let args: Vec<std::ffi::OsString> = std::env::args_os().collect();

    if args.get(1).is_some_and(|arg| arg == "msg") {
        let command = args[2..]
            .iter()
            .map(|arg| arg.to_string_lossy())
            .collect::<Vec<_>>()
            .join(" ");
        match ipc::client(&command) {
            Ok(()) => std::process::exit(0),
            Err(err) => {
                eprintln!("{err:#}");
                std::process::exit(1);
            }
        }
    }

    init_logger();

    let args: Vec<CString> = args
        .into_iter()
        .map(|arg| CString::new(arg.as_bytes()).expect("argv contains a NUL byte"))
        .collect();
    let mut argv: Vec<*mut c_char> = args.iter().map(|arg| arg.as_ptr() as *mut c_char).collect();
    argv.push(std::ptr::null_mut());

    let code = unsafe { ashell_qt_run(args.len() as c_int, argv.as_mut_ptr()) };
    std::process::exit(code);
}

fn init_logger() {
    struct Stderr;

    impl log::Log for Stderr {
        fn enabled(&self, metadata: &log::Metadata) -> bool {
            metadata.level() <= log::max_level()
        }

        fn log(&self, record: &log::Record) {
            if self.enabled(record.metadata()) {
                eprintln!("[{}] {}", record.level(), record.args());
            }
        }

        fn flush(&self) {}
    }

    static LOGGER: Stderr = Stderr;
    let _ = log::set_logger(&LOGGER).map(|()| log::set_max_level(log::LevelFilter::Info));
}
