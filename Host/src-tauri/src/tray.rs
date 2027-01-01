//! The tray icon: the state of the plant as a picture and a tooltip, the click that opens
//! the popup, and the menu (Host ADR-005, ADR-006).

use canopy_ble::link::{Phase, Snapshot};
use canopy_proto::status::Flags;
use tauri::image::Image;
use tauri::menu::{Menu, MenuItem, PredefinedMenuItem};
use tauri::tray::{MouseButton, MouseButtonState, TrayIcon, TrayIconBuilder, TrayIconEvent};
use tauri::{AppHandle, Result};

use crate::ac::Ac;
use crate::icon::{self, Icon};
use crate::{Tab, diary, open_larger_window, popup};

/// The tray icon, and what it shows, so that it is only redrawn when that changes.
pub struct Tray {
    tray: TrayIcon,
    shown: Option<(Icon, u32)>,
    tooltip: String,
}

impl Tray {
    pub fn new(app: &AppHandle) -> Result<Self> {
        let item = |id, text| MenuItem::with_id(app, id, text, true, None::<&str>);
        let menu = Menu::with_items(
            app,
            &[
                &item("open", "Open")?,
                &item("window", "Log and settings")?,
                &PredefinedMenuItem::separator(app)?,
                &item("quit", "Quit")?,
            ],
        )?;
        let size = icon_size(app);
        let tray = TrayIconBuilder::new()
            .icon(image(Icon::Disconnected, size))
            .tooltip("Canopy")
            .menu(&menu)
            .show_menu_on_left_click(false)
            .on_menu_event(|app, event| match event.id().as_ref() {
                "open" => popup::open(app),
                "window" => {
                    // Not from within the event: see `open_window`.
                    let app = app.clone();
                    tauri::async_runtime::spawn(async move { open_larger_window(&app, Tab::Log) });
                }
                "quit" => app.exit(0),
                _ => {}
            })
            .on_tray_icon_event(|tray, event| match event {
                TrayIconEvent::Click {
                    button: MouseButton::Left,
                    button_state,
                    rect,
                    ..
                } => match button_state {
                    MouseButtonState::Down => popup::icon_pressed(tray.app_handle()),
                    MouseButtonState::Up => popup::icon_released(tray.app_handle(), rect),
                },
                // It takes the place of the second press.
                TrayIconEvent::DoubleClick {
                    button: MouseButton::Left,
                    ..
                } => popup::icon_pressed(tray.app_handle()),
                _ => {}
            })
            .build(app)?;
        Ok(Self {
            tray,
            shown: Some((Icon::Disconnected, size)),
            tooltip: String::new(),
        })
    }

    /// Show this state. A failure is tried again at the next one, at most a minute later.
    pub fn show(&mut self, state: &Snapshot, ac: &Ac) {
        let (icon, tooltip) = look(state, ac);
        let wanted = Some((icon, icon_size(self.tray.app_handle())));
        if let Some((icon, size)) = wanted.filter(|_| wanted != self.shown) {
            diary::note(format_args!("Icon: {icon:?}, {size} px, \"{tooltip}\""));
            let done = self.tray.set_icon(Some(image(icon, size)));
            if let Err(e) = &done {
                diary::note(format_args!("The icon could not be shown: {e}"));
            }
            self.shown = wanted.filter(|_| done.is_ok());
        }
        if tooltip != self.tooltip && self.tray.set_tooltip(Some(&tooltip)).is_ok() {
            self.tooltip = tooltip;
        }
    }
}

/// The size Windows shows tray icons at: 16 px, times the display scaling.
fn icon_size(app: &AppHandle) -> u32 {
    let monitor = app.primary_monitor().ok().flatten();
    let scale = monitor.map_or(1.0, |m| m.scale_factor());
    (8.0 * scale).round() as u32 * 2
}

fn image(icon: Icon, size: u32) -> Image<'static> {
    Image::new_owned(icon::draw(icon, size), size, size)
}

/// The picture and the tooltip for a state.
fn look(state: &Snapshot, ac: &Ac) -> (Icon, String) {
    let text = match (&state.phase, &state.live) {
        (Phase::Connected, Some(live)) => {
            let (status, flags) = (&live.status, live.status.flags);
            let (mut icon, mut text) = match status.percent {
                Some(percent) => (
                    Icon::Soil(icon::step(percent, live.settings.critical_pct)),
                    format!("Soil {percent} %"),
                ),
                None if flags.has(Flags::OUT_OF_RANGE) => {
                    (Icon::NoReading, "Sensor not connected?".into())
                }
                None if flags.has(Flags::NOT_CALIBRATED) => {
                    (Icon::NoReading, "Soil sensor not calibrated yet".into())
                }
                None => (Icon::NoReading, "No soil reading".into()),
            };
            if flags.has(Flags::LIMIT_WARNING) {
                text += " · today's waterings are used up";
            }
            if flags.has(Flags::FAULT) {
                icon = Icon::Fault;
                text = format!("Watering did not work · {text}");
            }
            if let Some(ac) = ac.text() {
                text += " · ";
                text += &ac;
            }
            return (icon, text);
        }
        _ if state.refused => "Canopy: needs to be paired again",
        (Phase::NotPaired, _) => "Canopy: not paired yet",
        _ => "Canopy: not connected",
    };
    (Icon::Disconnected, text.into())
}

#[cfg(test)]
pub mod tests {
    use std::time::SystemTime;

    use canopy_ble::link::Live;
    use canopy_proto::settings::Settings;
    use canopy_proto::status::{Blockers, Pump, Status};

    use super::*;

    pub fn state(percent: Option<u8>, flags: u16) -> Snapshot {
        Snapshot {
            phase: Phase::Connected,
            live: Some(Live {
                status: Status {
                    percent,
                    millivolts: Some(1700),
                    reading_age_s: Some(1),
                    flags: Flags(flags),
                    blockers: Blockers(0),
                    pump: Pump::Off,
                    runs_24h: 0,
                    pump_elapsed_ds: 0,
                    pump_planned_ds: 0,
                    next_hourly_s: 60,
                    check_s: None,
                    cal_count: 0,
                    cal_wet: false,
                    cal_code: 0,
                    cal_mv: None,
                    cal_spread_mv: 0,
                    clock: None,
                    uptime_s: 5,
                    log_oldest: None,
                    log_newest: None,
                },
                settings: Settings {
                    automatic: false,
                    critical_pct: 55,
                    per_day: 1,
                    amount_ml: Some(30),
                    flow_dml: 100,
                    soak_min: 15,
                    dry_mv: None,
                    wet_mv: None,
                },
                at: SystemTime::now(),
            }),
            refused: false,
            problem: None,
            log_newest: 0,
        }
    }

    #[test]
    fn the_icon_and_tooltip_follow_the_state() {
        let check = |state: &Snapshot, icon, text: &str| {
            assert_eq!(look(state, &Ac::default()), (icon, text.to_string()));
            // What Windows has room for.
            assert!(text.encode_utf16().count() < 128);
        };
        check(&state(Some(100), 0), Icon::Soil(0), "Soil 100 %");
        check(&state(Some(55), 0), Icon::Soil(7), "Soil 55 %");
        check(
            &state(Some(50), Flags::LIMIT_WARNING),
            Icon::Soil(7),
            "Soil 50 % · today's waterings are used up",
        );
        check(
            &state(None, Flags::OUT_OF_RANGE | Flags::NOT_CALIBRATED),
            Icon::NoReading,
            "Sensor not connected?",
        );
        check(
            &state(None, Flags::NOT_CALIBRATED),
            Icon::NoReading,
            "Soil sensor not calibrated yet",
        );
        check(
            &state(Some(41), Flags::FAULT),
            Icon::Fault,
            "Watering did not work · Soil 41 %",
        );
        let on = Ac {
            on: Some(true),
            ..Ac::default()
        };
        let long = look(
            &state(
                None,
                Flags::NOT_CALIBRATED | Flags::LIMIT_WARNING | Flags::FAULT,
            ),
            &on,
        );
        assert!(long.1.ends_with("used up · AC Cool 24 °C"));
        assert!(long.1.encode_utf16().count() < 128);
        // Without a connection the last values are not the state any more.
        let mut lost = state(Some(41), Flags::FAULT);
        lost.phase = Phase::Searching;
        check(&lost, Icon::Disconnected, "Canopy: not connected");
        lost.refused = true;
        check(
            &lost,
            Icon::Disconnected,
            "Canopy: needs to be paired again",
        );
        lost = state(None, 0);
        lost.phase = Phase::NotPaired;
        check(&lost, Icon::Disconnected, "Canopy: not paired yet");
    }
}
