//! Pairing, which btleplug does not offer: BlueZ on Linux, WinRT on Windows.
//! "Just Works", no passkey (`System/PROTOCOL.md`, Security).

use btleplug::api::BDAddr;

use crate::{Error, Result};

#[cfg(target_os = "linux")]
mod os {
    use super::*;
    use bluez_async::{BluetoothSession, DeviceInfo};

    fn err(e: impl std::fmt::Display) -> Error {
        Error::Pairing(e.to_string())
    }

    async fn find(address: BDAddr) -> Result<(BluetoothSession, Option<DeviceInfo>)> {
        let (_, session) = BluetoothSession::new().await.map_err(err)?;
        let want = address.to_string();
        let device = session
            .get_devices()
            .await
            .map_err(err)?
            .into_iter()
            .find(|d| d.mac_address.to_string().eq_ignore_ascii_case(&want));
        Ok((session, device))
    }

    pub async fn is_paired(address: BDAddr) -> Result<bool> {
        Ok(find(address).await?.1.is_some_and(|d| d.paired))
    }

    pub async fn pair(address: BDAddr) -> Result<()> {
        let (session, device) = find(address).await?;
        let device = device.ok_or(Error::NotFound)?;
        let mut tries = 0;
        loop {
            tries += 1;
            match session
                .pair_with_timeout(&device.id, crate::PAIR_TIMEOUT)
                .await
            {
                // The connection could not be opened, often just after a scan, so the C6
                // has not refused anything: try again.
                Err(e)
                    if tries < crate::CONNECT_TRIES && e.to_string().contains("Page Timeout") =>
                {
                    tokio::time::sleep(crate::RETRY_DELAY).await;
                }
                r => return r.map_err(err),
            }
        }
    }

    pub async fn unpair(address: BDAddr) -> Result<()> {
        Err(Error::Pairing(format!(
            "on Linux use `bluetoothctl remove {address}`"
        )))
    }
}

#[cfg(target_os = "windows")]
mod os {
    use super::*;
    use windows::Devices::Bluetooth::BluetoothLEDevice;
    use windows::Devices::Enumeration::{
        DeviceInformationCustomPairing, DeviceInformationPairing, DevicePairingKinds,
        DevicePairingProtectionLevel, DevicePairingRequestedEventArgs, DevicePairingResultStatus,
        DeviceUnpairingResultStatus,
    };
    use windows::Foundation::TypedEventHandler;

    fn err(e: windows::core::Error) -> Error {
        Error::Pairing(e.to_string())
    }

    /// The device must be kept while its pairing is used.
    async fn open(address: BDAddr) -> Result<(BluetoothLEDevice, DeviceInformationPairing)> {
        // Windows gives no device (an error here) for an address it has not heard or paired.
        let device = BluetoothLEDevice::FromBluetoothAddressAsync(address.into())
            .map_err(err)?
            .await
            .map_err(|_| Error::NotFound)?;
        let pairing = device
            .DeviceInformation()
            .and_then(|i| i.Pairing())
            .map_err(err)?;
        Ok((device, pairing))
    }

    pub async fn is_paired(address: BDAddr) -> Result<bool> {
        match open(address).await {
            Ok((_device, pairing)) => pairing.IsPaired().map_err(err),
            Err(Error::NotFound) => Ok(false),
            Err(e) => Err(e),
        }
    }

    pub async fn pair(address: BDAddr) -> Result<()> {
        let (_device, pairing) = open(address).await?;
        // A desktop program has to accept the request itself: plain PairAsync needs a UI.
        let custom = pairing.Custom().map_err(err)?;
        let token = custom
            .PairingRequested(&TypedEventHandler::<
                DeviceInformationCustomPairing,
                DevicePairingRequestedEventArgs,
            >::new(|_, args| match args.as_ref() {
                Some(a) => a.Accept(),
                None => Ok(()),
            }))
            .map_err(err)?;
        let result = match custom.PairWithProtectionLevelAsync(
            DevicePairingKinds::ConfirmOnly,
            DevicePairingProtectionLevel::Encryption,
        ) {
            Ok(op) => op.await,
            Err(e) => Err(e),
        };
        let _ = custom.RemovePairingRequested(token);
        match result.and_then(|r| r.Status()).map_err(err)? {
            DevicePairingResultStatus::Paired | DevicePairingResultStatus::AlreadyPaired => Ok(()),
            // The number is from the DevicePairingResultStatus list in the WinRT documentation.
            s => Err(Error::Pairing(format!(
                "Windows reports pairing status {}",
                s.0
            ))),
        }
    }

    pub async fn unpair(address: BDAddr) -> Result<()> {
        let (_device, pairing) = open(address).await?;
        let status = pairing
            .UnpairAsync()
            .map_err(err)?
            .await
            .and_then(|r| r.Status())
            .map_err(err)?;
        match status {
            DeviceUnpairingResultStatus::Unpaired
            | DeviceUnpairingResultStatus::AlreadyUnpaired => Ok(()),
            s => Err(Error::Pairing(format!(
                "Windows reports unpairing status {}",
                s.0
            ))),
        }
    }
}

#[cfg(not(any(target_os = "linux", target_os = "windows")))]
mod os {
    use super::*;

    pub async fn is_paired(_: BDAddr) -> Result<bool> {
        Err(Error::Pairing("not supported on this system".into()))
    }
    pub async fn pair(_: BDAddr) -> Result<()> {
        Err(Error::Pairing("not supported on this system".into()))
    }
    pub async fn unpair(_: BDAddr) -> Result<()> {
        Err(Error::Pairing("not supported on this system".into()))
    }
}

/// Whether this computer holds a bond with the device.
pub async fn is_paired(address: BDAddr) -> Result<bool> {
    os::is_paired(address).await
}

/// Pair with a device heard in a scan. The C6 accepts only during its pairing window.
pub async fn pair(address: BDAddr) -> Result<()> {
    tokio::time::timeout(crate::PAIR_TIMEOUT, os::pair(address))
        .await
        .map_err(|_| Error::Timeout("pairing"))?
}

/// Forget the bond on this computer. The C6 keeps its side.
pub async fn unpair(address: BDAddr) -> Result<()> {
    os::unpair(address).await
}
