//! Commands and their results (`System/PROTOCOL.md`, Commands and Codes).

use crate::{DecodeError, VERSION, check, u16_at};

/// The settings to change; `None` leaves one as it is. The C6 changes all of them or none.
#[derive(Debug, Clone, Copy, Default, PartialEq, Eq)]
pub struct Change {
    pub automatic: Option<bool>,
    pub critical_pct: Option<u8>,
    /// 0 = not set.
    pub amount_ml: Option<u16>,
    /// In 0.1 ml/s.
    pub flow_dml: Option<u16>,
    pub soak_min: Option<u16>,
    pub per_day: Option<u8>,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum AcPower {
    Off = 0,
    /// Leave the power as it is.
    Keep = 1,
    /// Off to on, on to off.
    Switch = 2,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum AcMode {
    Cool = 1,
    Heat = 2,
    Auto = 3,
    Dry = 4,
    Fan = 5,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum AcFan {
    Low = 0,
    Medium = 1,
    High = 2,
    Auto = 3,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct Ac {
    pub power: AcPower,
    pub mode: AcMode,
    /// [`Ac::TEMP_C`]; the C6 refuses anything else.
    pub temp_c: u8,
    pub fan: AcFan,
}

impl Ac {
    pub const TEMP_C: std::ops::RangeInclusive<u8> = 16..=30;
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum Command {
    /// Unix seconds UTC. Send it just after a whole second.
    SetTime(u32),
    Acknowledge,
    StartWatering,
    StopPump,
    Calibrate {
        wet: bool,
    },
    ChangeSettings(Change),
    ClearSettingsReset,
    ReformatLog,
    /// Runs the pump for 10 s: the ml measured is the flow rate in 0.1 ml/s.
    FlowRun,
    /// One infrared frame with the full state. The C6 keeps nothing (System ADR-008).
    Ac(Ac),
}

impl Command {
    pub fn op(&self) -> u8 {
        match self {
            Self::SetTime(_) => 1,
            Self::Acknowledge => 2,
            Self::StartWatering => 3,
            Self::StopPump => 4,
            Self::Calibrate { .. } => 5,
            Self::ChangeSettings(_) => 6,
            Self::ClearSettingsReset => 7,
            Self::ReformatLog => 8,
            Self::FlowRun => 9,
            Self::Ac(_) => 10,
        }
    }

    /// `number` comes back in the result.
    pub fn encode(&self, number: u8) -> Vec<u8> {
        let mut b = vec![VERSION, number, self.op()];
        match *self {
            Self::SetTime(t) => b.extend(t.to_le_bytes()),
            Self::Calibrate { wet } => b.push(wet.into()),
            Self::ChangeSettings(c) => {
                let mask = [
                    c.automatic.is_some(),
                    c.critical_pct.is_some(),
                    c.amount_ml.is_some(),
                    c.flow_dml.is_some(),
                    c.soak_min.is_some(),
                    c.per_day.is_some(),
                ]
                .iter()
                .enumerate()
                .fold(0u8, |m, (id, &set)| m | u8::from(set) << id);
                b.extend([
                    mask,
                    c.automatic.unwrap_or_default().into(),
                    c.critical_pct.unwrap_or_default(),
                    c.per_day.unwrap_or_default(),
                ]);
                for v in [c.amount_ml, c.flow_dml, c.soak_min] {
                    b.extend(v.unwrap_or_default().to_le_bytes());
                }
            }
            Self::Ac(a) => b.extend([a.power as u8, a.mode as u8, a.temp_c, a.fan as u8]),
            _ => {}
        }
        b
    }
}

/// Why the C6 refused something, by number. 0 = OK.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct Code(pub u8);

impl Code {
    pub const OK: Self = Self(0);

    /// The reason in words, without its limit. A code this version doesn't know is shown
    /// by its number.
    pub fn text(self) -> String {
        match self.0 {
            0 => "OK",
            1 => "the C6 doesn't know this command: update its firmware",
            2 => "the C6 could not read the command",
            3 => "the C6 speaks another protocol version: update the older side",
            4 => "the pump is running",
            5 => "the pump is not running",
            6 => "there is no fault to acknowledge",
            7 => "the watering amount is not set",
            8 => "a setting is out of range",
            9 => "the pump would run longer than 75 s",
            10 => "the time is before 2026",
            11 => "a calibration is already running",
            12 => "the readings spread too much: keep the sensor still",
            13 => "the sensor reads out of range: is it connected?",
            14 => "dry must read at least 100 mV above wet",
            15 => "the sensor could not be read",
            16 => "the log works, so it is not reformatted",
            17 => "the log is unavailable",
            18 => "the C6's flash failed",
            19 => "replaced by a newer request",
            20 => "the pump did not start",
            21 => "the C6 is busy: try again",
            22 => "the infrared signal could not be sent",
            n => return format!("the C6 answered with code {n}, unknown to this program"),
        }
        .to_owned()
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct CommandResult {
    pub number: u8,
    pub op: u8,
    pub code: Code,
    /// The id of the setting refused.
    pub setting: Option<u8>,
    pub limit: Option<u16>,
}

impl CommandResult {
    pub fn decode(b: &[u8]) -> Result<Self, DecodeError> {
        check(b, 8)?;
        Ok(Self {
            number: b[1],
            op: b[2],
            code: Code(b[3]),
            setting: Some(b[4]).filter(|&v| v != 255),
            limit: Some(u16_at(b, 6)).filter(|&v| v != 0),
        })
    }

    /// Why it was refused, in words; `None` when it was not.
    pub fn refusal(&self) -> Option<String> {
        const NAMES: [&str; 6] = [
            "automatic watering",
            "the critical level (%)",
            "the watering amount (ml)",
            "the flow rate (0.1 ml/s)",
            "the soak delay (min)",
            "the waterings per day",
        ];
        match (self.code.0, self.limit) {
            (0, _) => None,
            (8, Some(limit)) => {
                let name = self
                    .setting
                    .and_then(|s| NAMES.get(usize::from(s)))
                    .unwrap_or(&"a setting");
                Some(format!(
                    "{name} is out of range: the nearest allowed value is {limit}"
                ))
            }
            (9, Some(ml)) => Some(format!(
                "{}: at this flow rate the largest amount is {ml} ml",
                self.code.text()
            )),
            _ => Some(self.code.text()),
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    // The example messages are the same as in FW/test/host/test_ble_command.c: change both
    // together.

    #[test]
    fn commands() {
        assert_eq!(
            Command::SetTime(1_798_478_178).encode(7),
            [1, 7, 1, 0x62, 0x99, 0x32, 0x6b]
        );
        assert_eq!(Command::Calibrate { wet: true }.encode(8), [1, 8, 5, 1]);
        for (c, op) in [
            (Command::Acknowledge, 2),
            (Command::StartWatering, 3),
            (Command::StopPump, 4),
            (Command::ClearSettingsReset, 7),
            (Command::ReformatLog, 8),
            (Command::FlowRun, 9),
        ] {
            assert_eq!(c.encode(10), [1, 10, op]);
        }
    }

    #[test]
    fn ac() {
        let ac = Ac {
            power: AcPower::Switch,
            mode: AcMode::Cool,
            temp_c: 22,
            fan: AcFan::High,
        };
        assert_eq!(Command::Ac(ac).encode(12), [1, 12, 10, 2, 1, 22, 2]);
    }

    #[test]
    fn change_settings() {
        let all = Change {
            automatic: Some(true),
            critical_pct: Some(45),
            amount_ml: Some(300),
            flow_dml: Some(100),
            soak_min: Some(20),
            per_day: Some(2),
        };
        assert_eq!(
            Command::ChangeSettings(all).encode(9),
            [1, 9, 6, 0x3f, 1, 45, 2, 0x2c, 0x01, 0x64, 0x00, 0x14, 0x00]
        );
        let one = Change {
            soak_min: Some(20),
            ..Default::default()
        };
        assert_eq!(
            Command::ChangeSettings(one).encode(9),
            [1, 9, 6, 0x10, 0, 0, 0, 0, 0, 0, 0, 20, 0]
        );
    }

    #[test]
    fn results() {
        let r = CommandResult::decode(&[1, 9, 6, 9, 2, 0, 0x77, 0x01]).unwrap();
        assert_eq!(
            r,
            CommandResult {
                number: 9,
                op: 6,
                code: Code(9),
                setting: Some(2),
                limit: Some(375),
            }
        );
        assert!(r.refusal().unwrap().contains("375 ml"));
        let ok = CommandResult::decode(&[1, 1, 2, 0, 255, 0, 0, 0]).unwrap();
        assert_eq!((ok.setting, ok.limit, ok.refusal()), (None, None, None));
        let range = CommandResult::decode(&[1, 1, 6, 8, 1, 0, 95, 0]).unwrap();
        assert_eq!(
            range.refusal().unwrap(),
            "the critical level (%) is out of range: the nearest allowed value is 95"
        );
        assert!(Code(99).text().contains("99"));
        assert!(CommandResult::decode(&[1, 1, 2, 0, 255, 0, 0]).is_err());
    }
}
