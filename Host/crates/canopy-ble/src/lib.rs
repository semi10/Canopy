//! BLE transport to the Canopy C6, shared by `canopy-cli` and the tray app.
//!
//! Scanning, pairing, and a [`Session`] that follows Status and Settings and sends
//! commands and fetches the log into a [`LogStore`].

use std::collections::HashSet;
use std::time::Duration;

use btleplug::api::{BDAddr, Central, CentralEvent, Manager as _, Peripheral as _, ScanFilter};
use btleplug::platform::Peripheral;
use btleplug::platform::{Adapter, Manager};
use futures::{Stream, StreamExt};
use tokio::time::{Instant, timeout_at};

#[cfg(target_os = "windows")]
pub mod diagnose;
pub mod link;
pub mod log_store;
pub mod pairing;
pub mod session;
pub use link::Link;
pub use log_store::LogStore;
pub use session::{Event, Session};

pub use btleplug;

/// Errors from the BLE layer.
#[derive(Debug, thiserror::Error)]
pub enum Error {
    #[error("Bluetooth error: {0}")]
    Ble(#[from] btleplug::Error),
    #[error("no Bluetooth adapter found")]
    NoAdapter,
    #[error("Bluetooth is switched off on this computer")]
    SwitchedOff,
    #[error("no Canopy C6 found")]
    NotFound,
    #[error("this computer is not paired with the C6")]
    NotPaired,
    #[error("there is no connection to the C6")]
    NotConnected,
    #[error("scanning failed: {0}")]
    Scan(String),
    #[error("pairing failed: {0}")]
    Pairing(String),
    #[error("the lookup failed: {0}")]
    Diagnose(String),
    #[error("{0} took too long")]
    Timeout(&'static str),
    #[error("the device lacks a Canopy characteristic: is its firmware up to date?")]
    NoService,
    #[error("log transfer failed: {0}")]
    Log(String),
    #[error("the log file: {0}")]
    Io(#[from] std::io::Error),
    #[error("{} does not hold a Canopy log", .0.display())]
    LogFile(std::path::PathBuf),
    #[error("the connection was lost")]
    Closed,
    #[error("unreadable message: {0}")]
    Decode(#[from] canopy_proto::DecodeError),
}

impl Error {
    /// Neither btleplug nor bluez-async has an error of its own for Bluetooth being
    /// switched off, so it is told by the system's text for it.
    fn or_switched_off(self) -> Self {
        let text = match &self {
            Error::Ble(e) => e.to_string(),
            Error::Scan(e) => e.clone(),
            _ => return self,
        };
        // Windows: "The device is not ready for use", seen on Windows 11. Linux: BlueZ.
        let signs = [
            "0x800710DF",
            "org.bluez.Error.NotReady",
            "Resource Not Ready",
        ];
        if signs.iter().any(|s| text.contains(s)) {
            Error::SwitchedOff
        } else {
            self
        }
    }
}

/// The C6's pairing window is a minute; pairing itself takes a few seconds.
const PAIR_TIMEOUT: Duration = Duration::from_secs(30);
const CONNECT_TIMEOUT: Duration = Duration::from_secs(20);
/// Opening a connection sometimes fails just after a scan (seen with BlueZ).
const CONNECT_TRIES: u32 = 3;
const RETRY_DELAY: Duration = Duration::from_millis(500);
/// How long to go on listening for a paired C6 once another one was heard.
const OWN_GRACE: Duration = Duration::from_secs(5);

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
    Ok(search(adapter, timeout, false).await?.0)
}

/// Like [`find`], but passes over a C6 this computer is not paired with, and says whether
/// it is. If only others are heard, the first of them comes back a little later.
pub async fn find_paired(adapter: &Adapter, timeout: Duration) -> Result<(Peripheral, bool)> {
    search(adapter, timeout, true).await
}

async fn search(
    adapter: &Adapter,
    timeout: Duration,
    prefer_paired: bool,
) -> Result<(Peripheral, bool)> {
    let ours = async |p: &Peripheral| match prefer_paired {
        true => pairing::is_paired(p.address()).await,
        false => Ok(true),
    };
    for p in adapter.peripherals().await? {
        if is_canopy(&p).await? && p.is_connected().await? && ours(&p).await? {
            return Ok((p, true));
        }
    }
    let mut events = adapter.events().await?;
    let scan = le_scan::start(adapter).await?;
    let mut deadline = Instant::now() + timeout;
    let mut other: Option<Peripheral> = None;
    let mut passed_over = HashSet::new();
    let found = loop {
        match timeout_at(deadline, hear(adapter, &mut events, &passed_over)).await {
            Ok(Ok(p)) => match ours(&p).await {
                Ok(true) => break Ok((p, true)),
                Ok(false) => {
                    passed_over.insert(p.address());
                    if other.is_none() {
                        deadline = deadline.min(Instant::now() + OWN_GRACE);
                        other = Some(p);
                    }
                }
                Err(e) => break Err(e),
            },
            Ok(Err(e)) => break Err(e),
            Err(_) => break other.map(|p| (p, false)).ok_or(Error::NotFound),
        }
    };
    le_scan::stop(adapter, scan).await?;
    found
}

/// The next C6 heard that is not in `passed_over`.
async fn hear(
    adapter: &Adapter,
    events: &mut (impl Stream<Item = CentralEvent> + Unpin),
    passed_over: &HashSet<BDAddr>,
) -> Result<Peripheral> {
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
        if heard && !passed_over.contains(&p.address()) && is_canopy(&p).await? {
            return Ok(p);
        }
    }
    Err(Error::NotFound)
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

/// Connect and look up the characteristics.
async fn connect(p: &Peripheral) -> Result<()> {
    let mut tries = 1;
    while let Err(e) = p.connect().await {
        if tries == CONNECT_TRIES {
            return Err(e.into());
        }
        tries += 1;
        tokio::time::sleep(RETRY_DELAY).await;
    }
    Ok(p.discover_services().await?)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn bluetooth_switched_off_is_recognised() {
        // As Windows 11 reported it (Host task 7.3).
        let text =
            r#"Error { code: HRESULT(0x800710DF), message: "The device is not ready for use." }"#;
        let off = Error::Ble(btleplug::Error::Other(text.into()));
        assert!(matches!(off.or_switched_off(), Error::SwitchedOff));
        let other = Error::Scan("something else".into());
        assert!(matches!(other.or_switched_off(), Error::Scan(_)));
    }
}
