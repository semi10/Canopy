//! Canopy BLE protocol: byte layouts shared by `canopy-cli` and the tray app.
//!
//! The source of truth is `System/PROTOCOL.md` (version 1). No I/O here.

use uuid::Uuid;

pub mod command;
pub mod history;
pub mod log;
pub mod settings;
pub mod status;
pub use command::{Ac, AcFan, AcMode, AcPower, Change, Command, CommandResult};
pub use settings::Settings;
pub use status::Status;

/// Advertised device name of the C6.
pub const DEVICE_NAME: &str = "Canopy";

/// Layout version, byte 0 of every message.
pub const VERSION: u8 = 1;

pub const SERVICE_UUID: Uuid = Uuid::from_u128(0xd3820001_79f4_4e49_aca7_f674ed03fcdc);
pub const STATUS_UUID: Uuid = Uuid::from_u128(0xd3820002_79f4_4e49_aca7_f674ed03fcdc);
pub const SETTINGS_UUID: Uuid = Uuid::from_u128(0xd3820003_79f4_4e49_aca7_f674ed03fcdc);
pub const COMMAND_UUID: Uuid = Uuid::from_u128(0xd3820004_79f4_4e49_aca7_f674ed03fcdc);
pub const LOG_UUID: Uuid = Uuid::from_u128(0xd3820005_79f4_4e49_aca7_f674ed03fcdc);

/// Why a message could not be read.
#[derive(Debug, Clone, Copy, PartialEq, Eq, thiserror::Error)]
pub enum DecodeError {
    #[error("message too short: {got} bytes, expected {want}")]
    TooShort { got: usize, want: usize },
    #[error(
        "the C6 speaks protocol version {0}, this program version {VERSION}: update the older one"
    )]
    Version(u8),
}

/// Checks the version and the length. A longer message is fine: new fields are added at the end.
fn check(b: &[u8], want: usize) -> Result<(), DecodeError> {
    match b.first() {
        Some(&v) if v != VERSION => Err(DecodeError::Version(v)),
        _ if b.len() < want => Err(DecodeError::TooShort { got: b.len(), want }),
        _ => Ok(()),
    }
}

fn u16_at(b: &[u8], i: usize) -> u16 {
    u16::from_le_bytes([b[i], b[i + 1]])
}

fn u32_at(b: &[u8], i: usize) -> u32 {
    u32::from_le_bytes([b[i], b[i + 1], b[i + 2], b[i + 3]])
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn device_name_matches_firmware() {
        assert_eq!(DEVICE_NAME, "Canopy");
    }

    #[test]
    fn uuids_match_the_protocol() {
        assert_eq!(
            SERVICE_UUID.to_string(),
            "d3820001-79f4-4e49-aca7-f674ed03fcdc"
        );
        assert_eq!(
            STATUS_UUID.to_string(),
            "d3820002-79f4-4e49-aca7-f674ed03fcdc"
        );
    }
}
