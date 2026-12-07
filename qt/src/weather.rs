use std::{env, ffi::CString};

use ashell_services::weather::{
    TemperatureUnit, Weather, WeatherData, WeatherLocation, WeatherQuery, WindSpeedUnit,
};
use chrono::{Timelike, Utc};
use futures::StreamExt;
use serde::Serialize;

use crate::{
    EventFn,
    config::{self, TempoLocation},
};

#[derive(Serialize)]
struct WeatherMessage {
    #[serde(rename = "type")]
    kind: &'static str,
    place: PlacePayload,
    temp_unit: &'static str,
    wind_unit: &'static str,
    current: CurrentPayload,
    hours: Vec<HourPayload>,
    days: Vec<DayPayload>,
}

#[derive(Serialize)]
struct PlacePayload {
    city: String,
    region: String,
}

#[derive(Serialize)]
struct CurrentPayload {
    time: i64,
    code: u32,
    temperature: f32,
    feels_like: f32,
    humidity: u32,
    wind_speed: f32,
    wind_direction: u32,
    is_day: bool,
}

#[derive(Serialize)]
struct HourPayload {
    time: i64,
    code: u32,
    temperature: f32,
    is_day: bool,
}

#[derive(Serialize)]
struct DayPayload {
    date: String,
    code: u32,
    min: f32,
    max: f32,
    wind_speed: f32,
    wind_direction: u32,
    humidity: u32,
}

pub async fn run(cb: EventFn) {
    let cfg = config::get();
    let Some(loc) = cfg.tempo_weather_location.as_ref() else {
        log::info!("tempo weather_location not set, weather module idle");
        return;
    };

    let location = match loc {
        TempoLocation::Current => WeatherLocation::Current,
        TempoLocation::City(city) => WeatherLocation::City(city.clone()),
        TempoLocation::Coordinates(lat, lon) => WeatherLocation::Coordinates(*lat, *lon),
    };

    let us = is_us_locale();
    let temperature_unit = if us {
        TemperatureUnit::Fahrenheit
    } else {
        TemperatureUnit::Celsius
    };
    let wind_speed_unit = match cfg.tempo_wind_speed_unit.as_deref() {
        Some("Kmh") => WindSpeedUnit::Kmh,
        Some("Mph") => WindSpeedUnit::Mph,
        Some("Ms") => WindSpeedUnit::Ms,
        _ if us => WindSpeedUnit::Mph,
        _ => WindSpeedUnit::Kmh,
    };

    let query = WeatherQuery {
        location,
        temperature_unit,
        wind_speed_unit,
        language: language_tag(),
    };

    let temp_unit = match temperature_unit {
        TemperatureUnit::Celsius => "°C",
        TemperatureUnit::Fahrenheit => "°F",
    };
    let wind_unit = match wind_speed_unit {
        WindSpeedUnit::Kmh => "km/h",
        WindSpeedUnit::Mph => "mph",
        WindSpeedUnit::Ms => "m/s",
    };

    loop {
        match Weather::connect(query.clone()).await {
            Ok(weather) => {
                let mut updates = Box::pin(weather.updates());
                while let Some(update) = updates.next().await {
                    if let Some(data) = update {
                        emit(cb, &data, temp_unit, wind_unit);
                    }
                }
            }
            Err(err) => log::warn!("weather: {err:#}"),
        }
        tokio::time::sleep(std::time::Duration::from_secs(60)).await;
    }
}

fn emit(cb: EventFn, data: &WeatherData, temp_unit: &'static str, wind_unit: &'static str) {
    let now = Utc::now().naive_utc();
    let now_hour = now.date().and_hms_opt(now.hour(), 0, 0).unwrap_or(now);

    let hours = data
        .hours
        .iter()
        .filter(|hour| hour.time >= now_hour)
        .take(24)
        .map(|hour| HourPayload {
            time: hour.time.and_utc().timestamp(),
            code: hour.code,
            temperature: hour.temperature,
            is_day: hour.is_day,
        })
        .collect();

    let days = data
        .days
        .iter()
        .map(|day| DayPayload {
            date: day.date.format("%Y-%m-%d").to_string(),
            code: day.code,
            min: day.temperature_min,
            max: day.temperature_max,
            wind_speed: day.wind_speed_max,
            wind_direction: day.wind_direction,
            humidity: day.humidity,
        })
        .collect();

    let message = WeatherMessage {
        kind: "weather",
        place: PlacePayload {
            city: data.place.city.clone(),
            region: data.place.region.clone(),
        },
        temp_unit,
        wind_unit,
        current: CurrentPayload {
            time: data.current.time.and_utc().timestamp(),
            code: data.current.code,
            temperature: data.current.temperature,
            feels_like: data.current.feels_like,
            humidity: data.current.humidity,
            wind_speed: data.current.wind_speed,
            wind_direction: data.current.wind_direction,
            is_day: data.current.is_day,
        },
        hours,
        days,
    };

    let Ok(json) = serde_json::to_string(&message) else {
        return;
    };
    let Ok(json) = CString::new(json) else {
        return;
    };
    cb(json.as_ptr());
}

fn is_us_locale() -> bool {
    env::var("LC_MEASUREMENT")
        .or_else(|_| env::var("LC_ALL"))
        .or_else(|_| env::var("LANG"))
        .is_ok_and(|loc| loc.starts_with("en_US"))
}

fn language_tag() -> String {
    let raw = env::var("LC_ALL")
        .or_else(|_| env::var("LC_MESSAGES"))
        .or_else(|_| env::var("LANG"))
        .unwrap_or_default();
    let code = raw.split(['.', '_', '-', '@']).next().unwrap_or_default();
    if code.len() >= 2 && code != "C" && code != "POSIX" {
        code.to_lowercase()
    } else {
        "en".into()
    }
}
