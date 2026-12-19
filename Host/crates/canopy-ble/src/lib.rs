//! BLE transport to the Canopy C6, shared by `canopy-cli` and the tray app.
//!
//! Phase 0 (Host 0.3) adds scanning; connection, bonding and the GATT
//! characteristics follow in Phase 5.

pub use btleplug;

/// Errors from the BLE layer.
#[derive(Debug, thiserror::Error)]
pub enum Error {
    #[error("Bluetooth error: {0}")]
    Ble(#[from] btleplug::Error),
    #[error("no Bluetooth adapter found")]
    NoAdapter,
}

pub type Result<T> = std::result::Result<T, Error>;
