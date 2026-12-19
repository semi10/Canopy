//! `canopy-cli`: drives the Canopy C6 over BLE without the tray app.
//! Commands are added per roadmap task (scan in Host 0.3, the rest in Phase 5).

use std::process::ExitCode;
use std::time::Duration;

use clap::{Parser, Subcommand};

#[derive(Parser)]
#[command(
    name = "canopy-cli",
    version,
    about = "Test tool for the Canopy C6 over Bluetooth LE"
)]
struct Cli {
    #[command(subcommand)]
    command: Command,
}

#[derive(Subcommand)]
enum Command {
    /// Look for advertising Canopy devices. Exit code 1 if none is found.
    Scan {
        /// Scan time in seconds
        #[arg(short, long, default_value_t = 5)]
        seconds: u64,
        /// Also list every other device heard
        #[arg(short, long)]
        all: bool,
    },
}

#[tokio::main]
async fn main() -> anyhow::Result<ExitCode> {
    match Cli::parse().command {
        Command::Scan { seconds, all } => scan(seconds, all).await,
    }
}

async fn scan(seconds: u64, all: bool) -> anyhow::Result<ExitCode> {
    let adapter = canopy_ble::adapter().await?;
    eprintln!("Scanning for {seconds} s...");
    let found = canopy_ble::scan(&adapter, Duration::from_secs(seconds)).await?;

    let canopies = found.iter().filter(|f| f.is_canopy()).count();
    for f in found.iter().filter(|f| all || f.is_canopy()) {
        let rssi = f.rssi.map_or("   ?".into(), |r| format!("{r:4}"));
        let mark = if f.is_canopy() { "  <- Canopy" } else { "" };
        println!(
            "{}  {} dBm  {}{mark}",
            f.address,
            rssi,
            f.name.as_deref().unwrap_or("(no name)")
        );
    }
    eprintln!("{} device(s) heard, {canopies} Canopy.", found.len());
    Ok(if canopies > 0 {
        ExitCode::SUCCESS
    } else {
        ExitCode::FAILURE
    })
}
