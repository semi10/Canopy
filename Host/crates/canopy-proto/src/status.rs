//! The Status message (`System/PROTOCOL.md`, Status).

use crate::{DecodeError, check, u16_at, u32_at};

const LEN: usize = 48;
const NONE_U8: u8 = 255;
const NONE_U16: u16 = 65535;

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum Pump {
    Off,
    Automatic,
    Manual,
    /// Started from the console or a flow calibration, or a value this version doesn't know.
    Other,
}

/// Independent conditions the C6 reports.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct Flags(pub u16);

impl Flags {
    pub const NOT_CALIBRATED: u16 = 1 << 0;
    pub const OUT_OF_RANGE: u16 = 1 << 1;
    pub const NO_READING: u16 = 1 << 2;
    pub const FAULT: u16 = 1 << 3;
    pub const LIMIT_WARNING: u16 = 1 << 4;
    pub const SETTINGS_RESET: u16 = 1 << 5;
    pub const LOG_UNAVAILABLE: u16 = 1 << 6;
    pub const CAL_RUNNING: u16 = 1 << 7;
    pub const CHECK_DUE: u16 = 1 << 8;

    pub fn has(self, bit: u16) -> bool {
        self.0 & bit != 0
    }
}

/// Why automatic watering is not ready, one bit each; 0 = ready.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct Blockers(pub u16);

impl Blockers {
    const TEXT: [&'static str; 7] = [
        "switched off",
        "no watering amount",
        "not calibrated",
        "sensor out of range",
        "fault",
        "daily limit reached",
        "busy",
    ];

    /// The reasons in words. A bit this version doesn't know is shown by its number.
    pub fn reasons(self) -> Vec<String> {
        (0..16)
            .filter(|i| self.0 & (1 << i) != 0)
            .map(|i| match Self::TEXT.get(i) {
                Some(t) => (*t).to_owned(),
                None => format!("reason {i}"),
            })
            .collect()
    }
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct Status {
    /// `None`: no valid %; the flags say why.
    pub percent: Option<u8>,
    pub millivolts: Option<u16>,
    /// `None`: no reading since boot.
    pub reading_age_s: Option<u16>,
    pub flags: Flags,
    pub blockers: Blockers,
    pub pump: Pump,
    pub runs_24h: u8,
    /// In 0.1 s.
    pub pump_elapsed_ds: u16,
    pub pump_planned_ds: u16,
    pub next_hourly_s: u16,
    pub check_s: Option<u16>,
    pub cal_count: u8,
    pub cal_wet: bool,
    pub cal_code: u8,
    pub cal_mv: Option<u16>,
    pub cal_spread_mv: u16,
    /// Unix seconds UTC; `None`: not set.
    pub clock: Option<u32>,
    pub uptime_s: u32,
    pub log_oldest: Option<u32>,
    pub log_newest: Option<u32>,
}

impl Status {
    pub fn decode(b: &[u8]) -> Result<Self, DecodeError> {
        check(b, LEN)?;
        let nz16 = |i| Some(u16_at(b, i)).filter(|&v| v != 0);
        let nz32 = |i| Some(u32_at(b, i)).filter(|&v| v != 0);
        let some16 = |i| Some(u16_at(b, i)).filter(|&v| v != NONE_U16);
        Ok(Self {
            percent: Some(b[1]).filter(|&v| v != NONE_U8),
            millivolts: nz16(2),
            reading_age_s: some16(4),
            flags: Flags(u16_at(b, 6)),
            blockers: Blockers(u16_at(b, 8)),
            pump: match b[10] {
                0 => Pump::Off,
                1 => Pump::Automatic,
                2 => Pump::Manual,
                _ => Pump::Other,
            },
            runs_24h: b[11],
            pump_elapsed_ds: u16_at(b, 12),
            pump_planned_ds: u16_at(b, 14),
            next_hourly_s: u16_at(b, 16),
            check_s: some16(18),
            cal_count: b[20],
            cal_wet: b[21] != 0,
            cal_code: b[22],
            cal_mv: nz16(24),
            cal_spread_mv: u16_at(b, 26),
            clock: nz32(28),
            uptime_s: u32_at(b, 32),
            log_oldest: nz32(36),
            log_newest: nz32(40),
        })
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    /// The same bytes as in FW/test/host/test_ble_status.c: change both together.
    const EXAMPLE: [u8; LEN] = [
        0x01, 0x2f, 0xa6, 0x06, 0x0c, 0x00, 0x10, 0x01, 0x60, 0x00, 0x02, 0x01, 0x0f, 0x00, 0x2c,
        0x01, 0xd5, 0x0d, 0xff, 0xff, 0x02, 0x01, 0x0c, 0x00, 0x6d, 0x06, 0x17, 0x00, 0x62, 0x99,
        0x32, 0x6b, 0x80, 0x51, 0x01, 0x00, 0x01, 0x00, 0x00, 0x00, 0x04, 0x03, 0x02, 0x01, 0x00,
        0x00, 0x00, 0x00,
    ];

    #[test]
    fn example_message() {
        let want = Status {
            percent: Some(47),
            millivolts: Some(1702),
            reading_age_s: Some(12),
            flags: Flags(Flags::LIMIT_WARNING | Flags::CHECK_DUE),
            blockers: Blockers(0x60),
            pump: Pump::Manual,
            runs_24h: 1,
            pump_elapsed_ds: 15,
            pump_planned_ds: 300,
            next_hourly_s: 3541,
            check_s: None,
            cal_count: 2,
            cal_wet: true,
            cal_code: 12,
            cal_mv: Some(1645),
            cal_spread_mv: 23,
            clock: Some(1_798_478_178),
            uptime_s: 86400,
            log_oldest: Some(1),
            log_newest: Some(16_909_060),
        };
        assert_eq!(Status::decode(&EXAMPLE), Ok(want));
    }

    #[test]
    fn none_values() {
        let mut b = [0u8; LEN];
        b[0] = 1;
        b[1] = 255;
        b[4..6].fill(0xff);
        let s = Status::decode(&b).unwrap();
        assert_eq!(
            (s.percent, s.millivolts, s.reading_age_s),
            (None, None, None)
        );
        assert_eq!((s.clock, s.log_oldest, s.log_newest), (None, None, None));
        assert_eq!(s.check_s, Some(0));
    }

    #[test]
    fn longer_is_fine_shorter_and_other_versions_are_not() {
        let mut long = EXAMPLE.to_vec();
        long.push(9);
        assert!(Status::decode(&long).is_ok());
        assert_eq!(
            Status::decode(&EXAMPLE[..47]),
            Err(DecodeError::TooShort { got: 47, want: 48 })
        );
        assert_eq!(
            Status::decode(&[]),
            Err(DecodeError::TooShort { got: 0, want: 48 })
        );
        assert_eq!(Status::decode(&[2, 0]), Err(DecodeError::Version(2)));
    }

    #[test]
    fn unknown_reasons_are_shown() {
        assert_eq!(Blockers(1 | 1 << 9).reasons(), ["switched off", "reason 9"]);
    }
}
