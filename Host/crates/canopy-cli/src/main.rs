//! `canopy-cli`: drives the Canopy C6 over BLE without the tray app.
//! Commands are added per roadmap task (scan in Host 0.3, the rest in Phase 5).

use std::process::ExitCode;
use std::time::Duration;

use btleplug::api::Peripheral as _;
use btleplug::platform::Peripheral;
use canopy_ble::{btleplug, pairing};
use canopy_proto::Status;
use canopy_proto::status::{Flags, Pump};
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
    /// Pair with the C6. First press its button three times: the blue LED blinks for a
    /// minute.
    Pair,
    /// Forget the C6 on this computer (Windows; the C6 keeps its side of the bond)
    Unpair,
    /// Show what the C6 is doing
    Status,
}

#[tokio::main]
async fn main() -> anyhow::Result<ExitCode> {
    match Cli::parse().command {
        Command::Scan { seconds, all } => scan(seconds, all).await,
        Command::Pair => pair().await,
        Command::Unpair => unpair().await,
        Command::Status => status().await,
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

async fn find() -> anyhow::Result<Peripheral> {
    let adapter = canopy_ble::adapter().await?;
    eprintln!("Looking for the C6...");
    let p = canopy_ble::find(&adapter, Duration::from_secs(15)).await?;
    eprintln!("Found {}", p.address());
    Ok(p)
}

async fn pair() -> anyhow::Result<ExitCode> {
    let p = find().await?;
    if pairing::is_paired(p.address()).await? {
        eprintln!("This computer is already paired with it.");
    } else {
        eprintln!("Pairing...");
        if let Err(e) = pairing::pair(p.address()).await {
            eprintln!("Is the blue LED blinking? If not, press the button three times first.");
            return Err(e.into());
        }
        println!("Paired.");
    }
    print_status(&canopy_ble::read_status(&p).await?);
    Ok(ExitCode::SUCCESS)
}

async fn unpair() -> anyhow::Result<ExitCode> {
    let p = find().await?;
    pairing::unpair(p.address()).await?;
    println!("Unpaired on this computer.");
    Ok(ExitCode::SUCCESS)
}

async fn status() -> anyhow::Result<ExitCode> {
    let p = find().await?;
    if !pairing::is_paired(p.address()).await? {
        anyhow::bail!("not paired: press the C6's button three times, then run `canopy-cli pair`");
    }
    print_status(&canopy_ble::read_status(&p).await?);
    Ok(ExitCode::SUCCESS)
}

fn print_status(s: &Status) {
    let mv = s
        .millivolts
        .map_or("no reading".into(), |v| format!("{v} mV"));
    let age = s
        .reading_age_s
        .map_or(String::new(), |a| format!(", {a} s ago"));
    match s.percent {
        Some(p) => println!("Moisture:   {p} % ({mv}{age})"),
        None => println!("Moisture:   no valid % ({mv}{age})"),
    }
    let ds = |v: u16| f32::from(v) / 10.0;
    match s.pump {
        Pump::Off => println!("Pump:       off"),
        kind => println!(
            "Pump:       {kind:?}, {:.1} of {:.1} s",
            ds(s.pump_elapsed_ds),
            ds(s.pump_planned_ds)
        ),
    }
    let blockers = s.blockers.reasons();
    println!(
        "Automatic:  {}; {} run(s) in 24 h, next reading in {} min",
        if blockers.is_empty() {
            "ready".into()
        } else {
            format!("not ready: {}", blockers.join(", "))
        },
        s.runs_24h,
        s.next_hourly_s / 60
    );
    if let Some(c) = s.check_s {
        println!("Check:      in {c} s");
    }
    for (bit, text) in [
        (
            Flags::FAULT,
            "FAULT: the last automatic watering did not work",
        ),
        (
            Flags::LIMIT_WARNING,
            "daily watering limit reached while the soil is dry",
        ),
        (Flags::NOT_CALIBRATED, "the sensor is not calibrated"),
        (Flags::OUT_OF_RANGE, "the sensor reads out of range"),
        (Flags::NO_READING, "no sensor reading"),
        (Flags::SETTINGS_RESET, "the settings were reset"),
        (Flags::LOG_UNAVAILABLE, "the log is unavailable"),
        (Flags::CAL_RUNNING, "a calibration is running"),
        (Flags::CHECK_DUE, "a check after watering is due"),
    ] {
        if s.flags.has(bit) {
            println!("Note:       {text}");
        }
    }
    match s.clock {
        Some(t) => println!("Clock:      Unix {t}, up {} s", s.uptime_s),
        None => println!("Clock:      not set, up {} s", s.uptime_s),
    }
    match (s.log_oldest, s.log_newest) {
        (Some(a), Some(b)) => println!("Log:        records {a}-{b}"),
        _ => println!("Log:        empty"),
    }
}
