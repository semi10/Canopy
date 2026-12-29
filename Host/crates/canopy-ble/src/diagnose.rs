//! What Windows itself answers when asked for the C6's services and characteristics.
//! btleplug turns a failed lookup into an empty list, which hides the reason.

use std::fmt::Display;
use std::future::IntoFuture;
use std::time::Duration;

use btleplug::api::BDAddr;
use canopy_proto::SERVICE_UUID;
use windows::Devices::Bluetooth::GenericAttributeProfile::{
    GattCommunicationStatus, GattDeviceService, GattOpenStatus, GattSharingMode,
};
use windows::Devices::Bluetooth::{BluetoothCacheMode, BluetoothLEDevice};
use windows::core::{GUID, Result as WinResult};

use crate::{Error, Result};

const STEP_TIMEOUT: Duration = Duration::from_secs(8);
/// Between the two rounds: does Windows catch up by itself while connected?
const PAUSE: Duration = Duration::from_secs(5);

const MODES: [(&str, BluetoothCacheMode); 2] = [
    ("from the C6", BluetoothCacheMode::Uncached),
    ("from Windows' memory", BluetoothCacheMode::Cached),
];

fn err(e: windows::core::Error) -> Error {
    Error::Diagnose(e.to_string())
}

fn status(s: GattCommunicationStatus) -> String {
    match s {
        GattCommunicationStatus::Success => "ok".into(),
        GattCommunicationStatus::Unreachable => "UNREACHABLE".into(),
        GattCommunicationStatus::ProtocolError => "PROTOCOL ERROR".into(),
        GattCommunicationStatus::AccessDenied => "ACCESS DENIED".into(),
        s => format!("status {}", s.0),
    }
}

fn open_status(s: GattOpenStatus) -> String {
    match s {
        GattOpenStatus::Success => "ok".into(),
        GattOpenStatus::AlreadyOpened => "already open".into(),
        GattOpenStatus::NotFound => "NOT FOUND".into(),
        GattOpenStatus::SharingViolation => "SHARING VIOLATION".into(),
        GattOpenStatus::AccessDenied => "ACCESS DENIED".into(),
        s => format!("status {}", s.0),
    }
}

/// Wait for one Windows operation. A failure is printed: it is what we are looking for.
async fn step<T, F>(what: impl Display, op: WinResult<F>) -> Option<T>
where
    F: IntoFuture<Output = WinResult<T>>,
{
    let result = match op {
        Ok(op) => tokio::time::timeout(STEP_TIMEOUT, op.into_future()).await,
        Err(e) => Ok(Err(e)),
    };
    match result {
        Ok(Ok(v)) => Some(v),
        Ok(Err(e)) => {
            println!("{what}: ERROR {e}");
            None
        }
        Err(_) => {
            println!("{what}: NO ANSWER in {} s", STEP_TIMEOUT.as_secs());
            None
        }
    }
}

/// Print two rounds of lookups. Changes nothing, on the C6 or in Windows' settings.
pub async fn run(address: BDAddr) -> Result<()> {
    let device = BluetoothLEDevice::FromBluetoothAddressAsync(address.into())
        .map_err(err)?
        .await
        .map_err(err)?;
    let paired = device
        .DeviceInformation()
        .and_then(|i| i.Pairing())
        .and_then(|p| p.IsPaired())
        .map_err(err)?;
    println!("Paired: {paired}");
    for round in 1..=2 {
        if round > 1 {
            tokio::time::sleep(PAUSE).await;
        }
        for (name, mode) in MODES {
            println!("\nRound {round}, services {name}:");
            services(&device, mode).await.map_err(err)?;
            let connected = device.ConnectionStatus().map_err(err)?.0 == 1;
            println!("  connected afterwards: {connected}");
        }
    }
    let _ = device.Close();
    Ok(())
}

async fn services(device: &BluetoothLEDevice, mode: BluetoothCacheMode) -> WinResult<()> {
    let op = device.GetGattServicesWithCacheModeAsync(mode);
    let Some(r) = step("  services", op).await else {
        return Ok(());
    };
    println!("  services: {}", status(r.Status()?));
    if r.Status()? != GattCommunicationStatus::Success {
        return Ok(());
    }
    for service in r.Services()? {
        println!(
            "  {:?} at handle {}",
            service.Uuid()?,
            service.AttributeHandle()?
        );
        if service.Uuid()? == GUID::from_u128(SERVICE_UUID.as_u128()) {
            characteristics(&service).await?;
        }
        let _ = service.Close();
    }
    Ok(())
}

async fn characteristics(service: &GattDeviceService) -> WinResult<()> {
    let op = service.OpenAsync(GattSharingMode::SharedReadAndWrite);
    if let Some(s) = step("    open", op).await {
        println!("    open: {}", open_status(s));
    }
    for (name, mode) in MODES {
        let what = format!("    characteristics {name}");
        let op = service.GetCharacteristicsWithCacheModeAsync(mode);
        let Some(r) = step(&what, op).await else {
            continue;
        };
        println!("{what}: {}", status(r.Status()?));
        if let Ok(code) = r.ProtocolError().and_then(|e| e.Value()) {
            println!("      Bluetooth error code {code}");
        }
        if r.Status()? == GattCommunicationStatus::Success {
            for c in r.Characteristics()? {
                println!("      {:?} at handle {}", c.Uuid()?, c.AttributeHandle()?);
            }
        }
    }
    Ok(())
}
