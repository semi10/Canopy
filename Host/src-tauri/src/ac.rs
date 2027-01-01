//! The AC panel. Nothing tells what the AC really does: the app remembers what it last
//! sent, and always sends the full state (System ADR-008).

use canopy_proto::command::{self, AcFan, AcMode, AcPower, Command};
use serde::{Deserialize, Serialize};
use tauri::State;
use tokio::sync::Notify;

use crate::settings::Settings;
use crate::{TheLink, diary, order};

#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
#[serde(rename_all = "camelCase")]
pub enum Mode {
    Cool,
    Heat,
    Auto,
    Dry,
    Fan,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
#[serde(rename_all = "camelCase")]
pub enum Fan {
    Low,
    Medium,
    High,
    Auto,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Deserialize)]
#[serde(rename_all = "camelCase")]
pub enum Power {
    Off,
    /// Only the mode, temperature or fan changes.
    Keep,
    /// The AC knows no "on": this switches it over, like the button on its remote.
    Switch,
}

/// The last state sent.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
#[serde(rename_all = "camelCase")]
pub struct Ac {
    /// Unknown until it was first switched from here.
    pub on: Option<bool>,
    pub mode: Mode,
    pub temp_c: u8,
    pub fan: Fan,
}

impl Default for Ac {
    fn default() -> Self {
        Self {
            on: None,
            mode: Mode::Cool,
            temp_c: 24,
            fan: Fan::Auto,
        }
    }
}

impl Ac {
    fn command(self, power: Power) -> command::Ac {
        command::Ac {
            power: match power {
                Power::Off => AcPower::Off,
                Power::Keep => AcPower::Keep,
                Power::Switch => AcPower::Switch,
            },
            mode: match self.mode {
                Mode::Cool => AcMode::Cool,
                Mode::Heat => AcMode::Heat,
                Mode::Auto => AcMode::Auto,
                Mode::Dry => AcMode::Dry,
                Mode::Fan => AcMode::Fan,
            },
            temp_c: self.temp_c,
            fan: match self.fan {
                Fan::Low => AcFan::Low,
                Fan::Medium => AcFan::Medium,
                Fan::High => AcFan::High,
                Fan::Auto => AcFan::Auto,
            },
        }
    }

    /// For the tray's tooltip, while the AC should be running.
    pub fn text(&self) -> Option<String> {
        (self.on == Some(true)).then(|| format!("AC {:?} {} °C", self.mode, self.temp_c))
    }
}

/// Tells the tray that the AC's state changed.
#[derive(Default)]
pub struct Changed(pub Notify);

#[tauri::command]
pub fn ac(settings: State<'_, Settings>) -> Ac {
    settings.kept().ac
}

/// Send this state. Returns what is now remembered; `want.on` is ignored.
#[tauri::command]
pub async fn ac_send(
    link: State<'_, TheLink>,
    settings: State<'_, Settings>,
    changed: State<'_, Changed>,
    want: Ac,
    power: Power,
) -> Result<Ac, String> {
    let what = format!(
        "AC {power:?}: {:?}, {} °C, fan {:?}",
        want.mode, want.temp_c, want.fan
    );
    order(&link, Command::Ac(want.command(power)), &what).await?;
    diary::note(format_args!("Sent: {what}"));
    let stored = settings.change(|kept| {
        let on = match power {
            Power::Off => Some(false),
            Power::Keep => kept.ac.on,
            Power::Switch => Some(true),
        };
        kept.ac = Ac { on, ..want };
    });
    if let Err(e) = stored {
        diary::note(format_args!("The AC's state could not be stored: {e}"));
    }
    changed.0.notify_one();
    Ok(settings.kept().ac)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn the_page_and_the_c6_get_the_same_state() {
        // As `ui/src/lib/ac.svelte.ts` writes it.
        let want: Ac =
            serde_json::from_str(r#"{"on":null,"mode":"cool","tempC":22,"fan":"high"}"#).unwrap();
        let power: Power = serde_json::from_str(r#""switch""#).unwrap();
        // The example of FW/test/host/test_ble_command.c.
        assert_eq!(
            Command::Ac(want.command(power)).encode(12),
            [1, 12, 10, 2, 1, 22, 2]
        );
    }

    #[test]
    fn the_tooltip_names_it_only_while_on() {
        let mut ac = Ac::default();
        assert_eq!(ac.text(), None);
        ac.on = Some(true);
        assert_eq!(ac.text().unwrap(), "AC Cool 24 °C");
    }
}
