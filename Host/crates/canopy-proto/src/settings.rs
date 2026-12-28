//! The Settings message (`System/PROTOCOL.md`, Settings).

use crate::{DecodeError, check, u16_at};

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct Settings {
    pub automatic: bool,
    pub critical_pct: u8,
    pub per_day: u8,
    /// `None`: not set, so nothing can be watered.
    pub amount_ml: Option<u16>,
    /// In 0.1 ml/s.
    pub flow_dml: u16,
    pub soak_min: u16,
    pub dry_mv: Option<u16>,
    pub wet_mv: Option<u16>,
}

impl Settings {
    pub fn decode(b: &[u8]) -> Result<Self, DecodeError> {
        check(b, 14)?;
        let set = |i| Some(u16_at(b, i)).filter(|&v| v != 0);
        Ok(Self {
            automatic: b[1] != 0,
            critical_pct: b[2],
            per_day: b[3],
            amount_ml: set(4),
            flow_dml: u16_at(b, 6),
            soak_min: u16_at(b, 8),
            dry_mv: set(10),
            wet_mv: set(12),
        })
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn example_message() {
        // The same bytes as in FW/test/host/test_ble_command.c: change both together.
        let b = [
            1, 1, 45, 2, 0x2c, 0x01, 0x64, 0x00, 0x14, 0x00, 0x6c, 0x07, 0x6d, 0x06,
        ];
        let want = Settings {
            automatic: true,
            critical_pct: 45,
            per_day: 2,
            amount_ml: Some(300),
            flow_dml: 100,
            soak_min: 20,
            dry_mv: Some(1900),
            wet_mv: Some(1645),
        };
        assert_eq!(Settings::decode(&b), Ok(want));
        assert!(Settings::decode(&b[..13]).is_err());
    }

    #[test]
    fn unset_values() {
        let s = Settings::decode(&[1, 0, 55, 1, 0, 0, 100, 0, 15, 0, 0, 0, 0, 0]).unwrap();
        assert_eq!((s.amount_ml, s.dry_mv, s.wet_mv), (None, None, None));
    }
}
