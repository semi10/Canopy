//! BLE transport to the Canopy C6, shared by `canopy-cli` and the tray app.
//!
//! Phase 0 (Host 0.3) has scanning; connection, bonding and the GATT
//! characteristics follow in Phase 5.

use std::collections::HashSet;
use std::time::Duration;

use btleplug::api::{BDAddr, Central, CentralEvent, Manager as _, Peripheral as _, ScanFilter};
use btleplug::platform::{Adapter, Manager};
use futures::StreamExt;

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

/// A device heard advertising during a scan.
#[derive(Debug, Clone)]
pub struct Found {
    pub address: BDAddr,
    pub name: Option<String>,
    pub rssi: Option<i16>,
}

impl Found {
    /// True if this is a Canopy C6 (by advertised name).
    pub fn is_canopy(&self) -> bool {
        self.name.as_deref() == Some(canopy_proto::DEVICE_NAME)
    }
}

/// The first Bluetooth adapter of the system.
pub async fn adapter() -> Result<Adapter> {
    let manager = Manager::new().await?;
    manager
        .adapters()
        .await?
        .into_iter()
        .next()
        .ok_or(Error::NoAdapter)
}

/// Scan for `duration` and return every device that advertised during it,
/// strongest signal first.
///
/// Only devices actually heard in this window are returned: they must have an
/// event during the scan **and** a signal strength. The OS (BlueZ in
/// particular) also lists cached or paired devices, and BlueZ sends update
/// events for some of them at scan start, but without an RSSI.
pub async fn scan(adapter: &Adapter, duration: Duration) -> Result<Vec<Found>> {
    let mut events = adapter.events().await?;
    adapter.start_scan(ScanFilter::default()).await?;

    let mut seen = HashSet::new();
    let deadline = tokio::time::sleep(duration);
    tokio::pin!(deadline);
    loop {
        tokio::select! {
            _ = &mut deadline => break,
            ev = events.next() => match ev {
                Some(CentralEvent::DeviceDiscovered(id) | CentralEvent::DeviceUpdated(id)) => {
                    seen.insert(id);
                }
                Some(_) => {}
                None => break,
            },
        }
    }
    adapter.stop_scan().await?;

    let mut found = Vec::new();
    for p in adapter.peripherals().await? {
        if !seen.contains(&p.id()) {
            continue;
        }
        let props = p.properties().await?.unwrap_or_default();
        let Some(rssi) = props.rssi else { continue };
        let address = p.address();
        // BlueZ reports the address as the name ("21-7C-...") when there is none.
        let name = props
            .local_name
            .or(props.advertisement_name)
            .filter(|n| n.replace('-', ":") != address.to_string());
        found.push(Found {
            address,
            name,
            rssi: Some(rssi),
        });
    }
    found.sort_by_key(|f| std::cmp::Reverse(f.rssi.unwrap_or(i16::MIN)));
    Ok(found)
}
