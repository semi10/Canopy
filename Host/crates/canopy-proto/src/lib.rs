//! Canopy BLE protocol: byte layouts shared by `canopy-cli` and the tray app.
//!
//! The source of truth is `System/PROTOCOL.md`. Layouts are added in Phase 5;
//! for now this crate only holds what every client needs to find the device.

/// Advertised device name of the C6.
pub const DEVICE_NAME: &str = "Canopy";

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn device_name_matches_firmware() {
        assert_eq!(DEVICE_NAME, "Canopy");
    }
}
