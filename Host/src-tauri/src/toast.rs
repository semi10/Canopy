//! Notifications: a watering that did not work, and a used-up daily limit (System ADR-011).
//! Nothing else notifies. A click on one opens the popup.

use std::time::{Duration, SystemTime};

use canopy_ble::link::{Phase, Snapshot};
use canopy_proto::status::Flags;
use tauri::AppHandle;
use tauri_plugin_notification::NotificationExt;

use crate::{diary, popup};

/// After this long without the C6, what it says counts as new: the fault may have been
/// confirmed at the box and come again meanwhile (Host ADR-007).
const FORGOTTEN_AFTER: Duration = Duration::from_secs(60 * 60);

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum Toast {
    Fault,
    DailyLimit,
    /// Asked for with `--test-toast`.
    Test,
}

impl Toast {
    /// Worded as in the popup.
    fn text(self) -> (&'static str, &'static str) {
        match self {
            Self::Fault => (
                "Watering did not work",
                "Check the water tank, the tube and the sensor. \
                 Automatic watering waits until you confirm.",
            ),
            Self::DailyLimit => (
                "The soil is dry again",
                "Today's waterings are used up. \
                 Canopy waters again as soon as the daily limit allows.",
            ),
            Self::Test => (
                "Test notification",
                "This is how Canopy tells you about a problem.",
            ),
        }
    }
}

/// What the C6 last said, to notify once about each problem and not every minute.
#[derive(Default)]
pub struct Watch {
    last: Option<(SystemTime, Flags)>,
}

impl Watch {
    /// The notifications this state calls for.
    pub fn new_problems(&mut self, state: &Snapshot) -> Vec<Toast> {
        let Some(live) = state
            .live
            .as_ref()
            .filter(|_| state.phase == Phase::Connected)
        else {
            return Vec::new();
        };
        let now = live.status.flags;
        // A clock that was set back gives no length of time: then nothing is forgotten.
        let before = self.last.filter(|(at, _)| {
            live.at
                .duration_since(*at)
                .map_or(true, |gap| gap <= FORGOTTEN_AFTER)
        });
        self.last = Some((live.at, now));
        let is_new = |flag| now.has(flag) && !before.is_some_and(|(_, flags)| flags.has(flag));
        [
            (Flags::FAULT, Toast::Fault),
            (Flags::LIMIT_WARNING, Toast::DailyLimit),
        ]
        .into_iter()
        .filter_map(|(flag, toast)| is_new(flag).then_some(toast))
        .collect()
    }
}

/// Call once at the start.
pub fn prepare(app: &AppHandle) {
    #[cfg(windows)]
    if let Err(e) = register(app) {
        diary::note(format_args!("Windows may not show notifications: {e}"));
    }
    let handle = app.clone();
    // It never fails on a computer.
    let _ = app.notification().on_action(move |_| {
        diary::note("Notification clicked");
        popup::open(&handle);
    });
}

pub fn show(app: &AppHandle, toast: Toast) {
    diary::note(format_args!("Notification: {toast:?}"));
    let (title, body) = toast.text();
    // The icon and the popup show the same problem, so a failure loses nothing.
    if let Err(e) = app.notification().builder().title(title).body(body).show() {
        diary::note(format_args!("The notification could not be shown: {e}"));
    }
}

/// Windows drops the notifications of a program it does not know. An installer would make it
/// known; the portable exe enters its name and icon itself, for this user only.
#[cfg(windows)]
fn register(app: &AppHandle) -> Result<(), Box<dyn std::error::Error>> {
    use tauri::Manager;

    let icon = app.path().app_local_data_dir()?.join("icon.png");
    std::fs::write(&icon, include_bytes!("../icons/128x128.png"))?;
    let id = &app.config().identifier;
    let key =
        windows_registry::CURRENT_USER.create(format!(r"Software\Classes\AppUserModelId\{id}"))?;
    key.set_string("DisplayName", "Canopy")?;
    key.set_string("IconUri", icon.to_string_lossy().as_ref())?;
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::tray::tests::state;

    /// Connected, `minutes` after the start, with these flags.
    fn at(minutes: u64, flags: u16) -> Snapshot {
        let mut state = state(Some(50), flags);
        let live = state.live.as_mut().unwrap();
        live.at = SystemTime::UNIX_EPOCH + Duration::from_secs(1_000_000 + minutes * 60);
        state
    }

    fn lost(mut state: Snapshot) -> Snapshot {
        state.phase = Phase::Searching;
        state
    }

    #[test]
    fn each_problem_notifies_once() {
        let mut watch = Watch::default();
        assert_eq!(watch.new_problems(&at(0, 0)), []);
        assert_eq!(watch.new_problems(&at(1, Flags::FAULT)), [Toast::Fault]);
        assert_eq!(watch.new_problems(&at(2, Flags::FAULT)), []);
        let both = Flags::FAULT | Flags::LIMIT_WARNING;
        assert_eq!(watch.new_problems(&at(3, both)), [Toast::DailyLimit]);
        // Confirmed, then it happens again.
        assert_eq!(watch.new_problems(&at(4, 0)), []);
        assert_eq!(watch.new_problems(&at(5, Flags::FAULT)), [Toast::Fault]);
        // Other flags are no reason.
        let other = Flags::NOT_CALIBRATED | Flags::OUT_OF_RANGE | Flags::SETTINGS_RESET;
        assert_eq!(watch.new_problems(&at(6, other)), []);
    }

    #[test]
    fn a_problem_found_on_connecting_notifies() {
        let mut watch = Watch::default();
        // Found at the start of the app.
        assert_eq!(watch.new_problems(&at(0, Flags::FAULT)), [Toast::Fault]);
        // A short loss of the connection is no reason to repeat it, nor are old values.
        assert_eq!(watch.new_problems(&lost(at(1, Flags::FAULT))), []);
        assert_eq!(watch.new_problems(&at(10, Flags::FAULT)), []);
        // One that came while the C6 was away.
        assert_eq!(watch.new_problems(&lost(at(10, Flags::FAULT))), []);
        let both = Flags::FAULT | Flags::LIMIT_WARNING;
        assert_eq!(watch.new_problems(&at(20, both)), [Toast::DailyLimit]);
        // The next morning it counts as new.
        assert_eq!(
            watch.new_problems(&at(900, both)),
            [Toast::Fault, Toast::DailyLimit]
        );
        // A clock set back.
        assert_eq!(watch.new_problems(&at(700, both)), []);
    }
}
