//! BLE transport to the Canopy C6, shared by `canopy-cli` and the tray app.
//!
//! Scanning, pairing (Host 5.3) and reading Status. Commands, settings,
//! notifications and the log follow in Host 5.2.

use std::collections::HashSet;
use std::time::Duration;

use btleplug::api::{BDAddr, Central, CentralEvent, Manager as _, Peripheral as _, ScanFilter};
use btleplug::platform::Peripheral;
use btleplug::platform::{Adapter, Manager};
use canopy_proto::Status;
use futures::StreamExt;

pub mod pairing;

pub use btleplug;

/// Errors from the BLE layer.
#[derive(Debug, thiserror::Error)]
pub enum Error {
    #[error("Bluetooth error: {0}")]
    Ble(#[from] btleplug::Error),
    #[error("no Bluetooth adapter found")]
    NoAdapter,
    #[error("no Canopy C6 found")]
    NotFound,
    #[error("scanning failed: {0}")]
    Scan(String),
    #[error("pairing failed: {0}")]
    Pairing(String),
    #[error("{0} took too long")]
    Timeout(&'static str),
    #[error("the device has no Canopy Status: is its firmware up to date?")]
    NoService,
    #[error("unreadable message: {0}")]
    Decode(#[from] canopy_proto::DecodeError),
}

/// The C6's pairing window is a minute; pairing itself takes a few seconds.
const PAIR_TIMEOUT: Duration = Duration::from_secs(30);
const CONNECT_TIMEOUT: Duration = Duration::from_secs(20);
/// Opening a connection sometimes fails just after a scan (seen with BlueZ).
const CONNECT_TRIES: u32 = 3;
const RETRY_DELAY: Duration = Duration::from_millis(500);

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

/// Find a C6 by the Canopy service UUID: one already connected to this computer, or
/// the first one heard within `timeout`.
pub async fn find(adapter: &Adapter, timeout: Duration) -> Result<Peripheral> {
    for p in adapter.peripherals().await? {
        if is_canopy(&p).await? && p.is_connected().await? {
            return Ok(p);
        }
    }
    let mut events = adapter.events().await?;
    let scan = le_scan::start(adapter).await?;
    let found = tokio::time::timeout(timeout, async {
        while let Some(ev) = events.next().await {
            let (CentralEvent::DeviceDiscovered(id)
            | CentralEvent::DeviceUpdated(id)
            | CentralEvent::ServicesAdvertisement { id, .. }) = ev
            else {
                continue;
            };
            let p = adapter.peripheral(&id).await?;
            // The signal strength shows it was heard now, not remembered by the system.
            let heard = p.properties().await?.is_some_and(|x| x.rssi.is_some());
            if heard && is_canopy(&p).await? {
                return Ok(p);
            }
        }
        Err(Error::NotFound)
    })
    .await
    .unwrap_or(Err(Error::NotFound));
    le_scan::stop(adapter, scan).await?;
    found
}

/// On Linux btleplug's scan takes turns with a Bluetooth Classic scan of about 10 s, so
/// the C6 can go unheard that long. This asks BlueZ for Bluetooth LE only; what it
/// hears still arrives as btleplug events.
#[cfg(target_os = "linux")]
mod le_scan {
    use super::{Adapter, Error, Result};
    use bluez_async::{BluetoothError, BluetoothSession, DiscoveryFilter, Transport};

    fn err(e: BluetoothError) -> Error {
        Error::Scan(e.to_string())
    }

    pub async fn start(_: &Adapter) -> Result<BluetoothSession> {
        let (_, session) = BluetoothSession::new().await.map_err(err)?;
        let filter = DiscoveryFilter {
            transport: Some(Transport::Le),
            duplicate_data: Some(true),
            ..Default::default()
        };
        session
            .start_discovery_with_filter(&filter)
            .await
            .map_err(err)?;
        Ok(session)
    }

    pub async fn stop(_: &Adapter, session: BluetoothSession) -> Result<()> {
        session.stop_discovery().await.map_err(err)
    }
}

#[cfg(not(target_os = "linux"))]
mod le_scan {
    use super::{Adapter, Central, Result, ScanFilter};

    pub async fn start(adapter: &Adapter) -> Result<()> {
        Ok(adapter.start_scan(ScanFilter::default()).await?)
    }

    pub async fn stop(adapter: &Adapter, _: ()) -> Result<()> {
        Ok(adapter.stop_scan().await?)
    }
}

async fn is_canopy(p: &Peripheral) -> Result<bool> {
    let props = p.properties().await?.unwrap_or_default();
    Ok(props.services.contains(&canopy_proto::SERVICE_UUID))
}

/// Connect, read Status once and disconnect. Needs a bond (see [`pairing`]).
pub async fn read_status(p: &Peripheral) -> Result<Status> {
    let result = tokio::time::timeout(CONNECT_TIMEOUT, async {
        let mut tries = 1;
        while let Err(e) = p.connect().await {
            if tries == CONNECT_TRIES {
                return Err(e.into());
            }
            tries += 1;
            tokio::time::sleep(RETRY_DELAY).await;
        }
        p.discover_services().await?;
        let chars = p.characteristics();
        let c = chars
            .iter()
            .find(|c| c.uuid == canopy_proto::STATUS_UUID)
            .ok_or(Error::NoService)?;
        Ok(Status::decode(&p.read(c).await?)?)
    })
    .await
    .unwrap_or(Err(Error::Timeout("reading Status")));
    // Whatever happened, don't keep one of the C6's two connections.
    let _ = p.disconnect().await;
    result
}
