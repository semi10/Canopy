//! `canopy-cli`: drives the Canopy C6 over BLE without the tray app.
//! Commands are added per roadmap task (scan in Host 0.3, the rest in Phase 5).

use clap::Parser;

#[derive(Parser)]
#[command(
    name = "canopy-cli",
    version,
    about = "Test tool for the Canopy C6 over Bluetooth LE"
)]
struct Cli {}

#[tokio::main]
async fn main() -> anyhow::Result<()> {
    let _cli = Cli::parse();
    println!(
        "canopy-cli {} (device name: {})",
        env!("CARGO_PKG_VERSION"),
        canopy_proto::DEVICE_NAME
    );
    Ok(())
}
