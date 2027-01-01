//! `canopy-cli`: drives the Canopy C6 over BLE without the tray app.

use std::path::PathBuf;
use std::process::ExitCode;
use std::time::{Duration, SystemTime, UNIX_EPOCH};

use btleplug::api::Peripheral as _;
use btleplug::platform::Peripheral;
use canopy_ble::link::Bluetooth;
use canopy_ble::{Event, Link, LogStore, Session, btleplug, pairing};
use canopy_proto::command::Code;
use canopy_proto::history::utc;
use canopy_proto::log::{Record, Time};
use canopy_proto::status::{Flags, Pump};
use canopy_proto::{Ac, AcFan, AcMode, AcPower, Change, Command as Request, Settings, Status};
use clap::{Parser, Subcommand, ValueEnum};
use tokio::time::Instant;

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
    /// Pair with the C6. First press its button three times: the blue LED blinks until
    /// it is paired, a minute at most.
    Pair,
    /// Forget the C6 on this computer (Windows; the C6 keeps its side of the bond)
    Unpair,
    /// Show what Windows finds on the C6, step by step (Windows only). Changes nothing
    Diagnose,
    /// Show what the C6 is doing
    Status {
        /// Stay connected this many seconds and show every change
        #[arg(short, long, value_name = "SECONDS")]
        watch: Option<u64>,
    },
    /// Show the settings
    Settings,
    /// Change one or more settings: all of them or none
    Set {
        /// Automatic watering
        #[arg(long)]
        auto: Option<Switch>,
        /// Critical level in %, 5-95
        #[arg(long)]
        critical: Option<u8>,
        /// Watering amount in ml, 1-500; 0 = not set
        #[arg(long)]
        amount: Option<u16>,
        /// Flow rate in ml/s, 1.0-50.0
        #[arg(long, value_parser = flow_rate)]
        flow: Option<u16>,
        /// Soak delay in minutes, 1-120
        #[arg(long)]
        soak: Option<u16>,
        /// Automatic waterings per day, 1-4
        #[arg(long)]
        per_day: Option<u8>,
    },
    /// Set the C6's clock to this computer's
    Time,
    /// Acknowledge the fault
    Ack,
    /// Start manual watering with the set amount. RUNS THE PUMP
    Water,
    /// Stop the pump, whoever started it
    Stop,
    /// Take a calibration point, about 10 s
    Calibrate { point: Point },
    /// Flow calibration. RUNS THE PUMP for 10 s: catch the water and measure it
    FlowRun,
    /// Send the AC a full state by infrared. It gives no answer: look at the AC
    Ac {
        mode: Mode,
        /// Temperature in °C, 16-30
        #[arg(value_parser = clap::value_parser!(u8).range(16..=30))]
        temperature: u8,
        fan: Fan,
        /// Also switch the power over: off to on, on to off
        #[arg(long)]
        power: bool,
    },
    /// Clear the "settings were reset" flag
    ClearReset,
    /// Fetch the new log records into a file and show the newest
    Log {
        /// This computer's copy of the log
        #[arg(short, long, default_value = "canopy-log.bin")]
        file: PathBuf,
        /// How many to show
        #[arg(short, long, default_value_t = 20)]
        show: usize,
        /// Only show what the file holds, without connecting
        #[arg(long)]
        offline: bool,
    },
    /// Stay connected as the tray app does, coming back after a lost connection, and show
    /// what changes. Fetches the log too
    Follow {
        /// How long, in seconds
        #[arg(default_value_t = 300)]
        seconds: u64,
        #[arg(short, long, default_value = "canopy-log.bin")]
        file: PathBuf,
    },
    /// Erase the log and start it again. Refused unless the log is unavailable
    ReformatLog,
}

#[derive(Clone, Copy, ValueEnum)]
enum Mode {
    Cool,
    Heat,
    Auto,
    Dry,
    Fan,
    /// The separate "off" code
    Off,
}

#[derive(Clone, Copy, ValueEnum)]
enum Fan {
    Low,
    Med,
    High,
    Auto,
}

fn ac(mode: Mode, temp_c: u8, fan: Fan, switch: bool) -> anyhow::Result<Ac> {
    anyhow::ensure!(
        !(switch && matches!(mode, Mode::Off)),
        "`off` and --power exclude each other"
    );
    Ok(Ac {
        power: match mode {
            Mode::Off => AcPower::Off,
            _ if switch => AcPower::Switch,
            _ => AcPower::Keep,
        },
        mode: match mode {
            Mode::Cool | Mode::Off => AcMode::Cool,
            Mode::Heat => AcMode::Heat,
            Mode::Auto => AcMode::Auto,
            Mode::Dry => AcMode::Dry,
            Mode::Fan => AcMode::Fan,
        },
        temp_c,
        fan: match fan {
            Fan::Low => AcFan::Low,
            Fan::Med => AcFan::Medium,
            Fan::High => AcFan::High,
            Fan::Auto => AcFan::Auto,
        },
    })
}

#[derive(Clone, Copy, ValueEnum)]
enum Switch {
    On,
    Off,
}

#[derive(Clone, Copy, ValueEnum)]
enum Point {
    /// The pot's soil when truly dry: 0 %
    Dry,
    /// The soil after a thorough watering, drained: 100 %
    Wet,
}

/// ml/s to the protocol's 0.1 ml/s. The C6 checks the range.
fn flow_rate(s: &str) -> Result<u16, String> {
    let v: f64 = s.parse().map_err(|_| "not a number".to_owned())?;
    let tenths = (v * 10.0).round();
    if (0.0..=65535.0).contains(&tenths) {
        Ok(tenths as u16)
    } else {
        Err("out of range".into())
    }
}

#[tokio::main]
async fn main() -> anyhow::Result<ExitCode> {
    match Cli::parse().command {
        Command::Scan { seconds, all } => scan(seconds, all).await,
        Command::Pair => pair().await,
        Command::Unpair => unpair().await,
        Command::Diagnose => diagnose().await,
        Command::Status { watch } => status(watch).await,
        Command::Settings => settings().await,
        Command::Set {
            auto,
            critical,
            amount,
            flow,
            soak,
            per_day,
        } => {
            let change = Change {
                automatic: auto.map(|a| matches!(a, Switch::On)),
                critical_pct: critical,
                amount_ml: amount,
                flow_dml: flow,
                soak_min: soak,
                per_day,
            };
            anyhow::ensure!(
                change != Change::default(),
                "nothing to change: see `canopy-cli set --help`"
            );
            send(Request::ChangeSettings(change)).await
        }
        Command::Time => time().await,
        Command::Ack => send(Request::Acknowledge).await,
        Command::Water => send(Request::StartWatering).await,
        Command::Stop => send(Request::StopPump).await,
        Command::Calibrate { point } => calibrate(matches!(point, Point::Wet)).await,
        Command::FlowRun => send(Request::FlowRun).await,
        Command::Ac {
            mode,
            temperature,
            fan,
            power,
        } => send(Request::Ac(ac(mode, temperature, fan, power)?)).await,
        Command::ClearReset => send(Request::ClearSettingsReset).await,
        Command::Log {
            file,
            show,
            offline,
        } => log(&file, show, offline).await,
        Command::Follow { seconds, file } => follow_link(seconds, &file).await,
        Command::ReformatLog => send(Request::ReformatLog).await,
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
    let s = Session::open(&p).await?;
    print_status(&s.status);
    s.close().await;
    Ok(ExitCode::SUCCESS)
}

async fn unpair() -> anyhow::Result<ExitCode> {
    let p = find().await?;
    pairing::unpair(p.address()).await?;
    println!("Unpaired on this computer.");
    Ok(ExitCode::SUCCESS)
}

#[cfg(target_os = "windows")]
async fn diagnose() -> anyhow::Result<ExitCode> {
    let p = find().await?;
    canopy_ble::diagnose::run(p.address()).await?;
    Ok(ExitCode::SUCCESS)
}

#[cfg(not(target_os = "windows"))]
async fn diagnose() -> anyhow::Result<ExitCode> {
    anyhow::bail!("only on Windows")
}

async fn open() -> anyhow::Result<Session> {
    let p = find().await?;
    if !pairing::is_paired(p.address()).await? {
        anyhow::bail!("not paired: press the C6's button three times, then run `canopy-cli pair`");
    }
    Ok(Session::open(&p).await?)
}

async fn status(watch: Option<u64>) -> anyhow::Result<ExitCode> {
    let mut s = open().await?;
    print_status(&s.status);
    let result = match watch {
        Some(seconds) => follow(&mut s, Duration::from_secs(seconds)).await,
        None => Ok(()),
    };
    s.close().await;
    result.map(|()| ExitCode::SUCCESS)
}

async fn follow(s: &mut Session, time: Duration) -> anyhow::Result<()> {
    let start = Instant::now();
    while let Some(event) = s.next(start + time).await? {
        println!("\n--- after {:.1} s", start.elapsed().as_secs_f32());
        match event {
            Event::Status(s) => print_status(&s),
            Event::Settings(s) => print_settings(&s),
            Event::Result(_) | Event::Log(_) => {}
        }
    }
    Ok(())
}

async fn settings() -> anyhow::Result<ExitCode> {
    let s = open().await?;
    print_settings(&s.settings);
    s.close().await;
    Ok(ExitCode::SUCCESS)
}

/// Send one command and say how it went. Exit code 1 if the C6 refused it.
async fn send(request: Request) -> anyhow::Result<ExitCode> {
    let mut s = open().await?;
    let result = s.command(request).await;
    // The change it made arrives just after the result.
    let after = Instant::now() + Duration::from_millis(500);
    while result.is_ok() && s.next(after).await?.is_some() {}
    let (status, settings) = (s.status.clone(), s.settings);
    s.close().await;
    if let Some(why) = result?.refusal() {
        println!("Refused: {why}.");
        return Ok(ExitCode::FAILURE);
    }
    println!("Done.");
    match request {
        Request::ChangeSettings(_) => print_settings(&settings),
        Request::FlowRun => println!(
            "The pump runs for 10 s. Then: canopy-cli set --flow <the ml measured, divided by 10>"
        ),
        Request::Ac(_) => println!("The C6 sent the infrared signal. Did the AC react?"),
        _ => print_status(&status),
    }
    Ok(ExitCode::SUCCESS)
}

async fn log(file: &std::path::Path, show: usize, offline: bool) -> anyhow::Result<ExitCode> {
    let mut store = LogStore::open(file)?;
    if !offline {
        let mut s = open().await?;
        let start = Instant::now();
        let result = store.update(&mut s, 0).await;
        s.close().await;
        let done = result?;
        if let Some(old) = done.old_log {
            println!(
                "The C6's log has started again. The old one is kept in {}.",
                old.display()
            );
        }
        println!(
            "{} new record(s) in {:.1} s.",
            done.new,
            start.elapsed().as_secs_f32()
        );
    }
    for r in store.newest(show)? {
        print_record(&r);
    }
    Ok(ExitCode::SUCCESS)
}

async fn follow_link(seconds: u64, file: &std::path::Path) -> anyhow::Result<ExitCode> {
    let link = Link::start(Bluetooth::default(), file)?;
    let mut state = link.state();
    let start = Instant::now();
    let mut shown = None;
    loop {
        let s = state.borrow_and_update().clone();
        let live = s.live.as_ref();
        let line = format!(
            "{:?}{}{}, moisture {} mV, pump {}, log to #{}",
            s.phase,
            if s.refused {
                " (refused: pair again)"
            } else {
                ""
            },
            s.problem.map_or(String::new(), |p| format!(" ({p})")),
            live.and_then(|l| l.status.millivolts)
                .map_or("?".into(), |v| v.to_string()),
            live.map_or("?".into(), |l| format!("{:?}", l.status.pump)),
            s.log_newest,
        );
        if shown.as_ref() != Some(&line) {
            println!("[{:7.1} s] {line}", start.elapsed().as_secs_f32());
            shown = Some(line);
        }
        let end = start + Duration::from_secs(seconds);
        match tokio::time::timeout_at(end, state.changed()).await {
            Ok(changed) => changed?,
            Err(_) => break,
        }
    }
    link.stop().await;
    println!("Closed.");
    Ok(ExitCode::SUCCESS)
}

fn print_record(r: &Record) {
    let time = match r.time {
        Time::Clock(t) => utc(t),
        Time::SinceBoot(s) => format!("{s} s after the start"),
    };
    println!("#{:<7} {time:<24} {}", r.seq, r.describe());
}

async fn time() -> anyhow::Result<ExitCode> {
    let mut s = open().await?;
    // The time goes in whole seconds: send it as one begins.
    let now = SystemTime::now().duration_since(UNIX_EPOCH)?;
    let next = now.as_secs() + 1;
    tokio::time::sleep(Duration::from_secs(next) - now).await;
    let result = s.command(Request::SetTime(u32::try_from(next)?)).await;
    s.close().await;
    Ok(match result?.refusal() {
        Some(why) => {
            println!("Refused: {why}.");
            ExitCode::FAILURE
        }
        None => {
            println!("Clock set to Unix {next}.");
            ExitCode::SUCCESS
        }
    })
}

async fn calibrate(wet: bool) -> anyhow::Result<ExitCode> {
    let mut s = open().await?;
    let result = take_point(&mut s, wet).await;
    s.close().await;
    let (code, point) = result?;
    let measured = point.map_or(String::new(), |(mv, spread)| {
        format!(" ({mv} mV, readings spread {spread} mV)")
    });
    Ok(if code == Code::OK {
        println!("Stored{measured}.");
        ExitCode::SUCCESS
    } else {
        println!("Not stored: {}{measured}.", code.text());
        ExitCode::FAILURE
    })
}

/// Start it and wait for its result, which comes in Status.
async fn take_point(s: &mut Session, wet: bool) -> anyhow::Result<(Code, Option<(u16, u16)>)> {
    let before = s.status.cal_count;
    let started = s.command(Request::Calibrate { wet }).await?;
    if started.code != Code::OK {
        return Ok((started.code, None));
    }
    eprintln!("Taking 10 readings: keep the sensor still...");
    let until = Instant::now() + Duration::from_secs(20);
    while s.status.cal_count == before {
        if s.next(until).await?.is_none() {
            anyhow::bail!("no result after 20 s: see `canopy-cli status`");
        }
    }
    let st = &s.status;
    Ok((
        Code(st.cal_code),
        st.cal_mv.map(|mv| (mv, st.cal_spread_mv)),
    ))
}

fn print_settings(s: &Settings) {
    let mv = |v: Option<u16>| v.map_or("not set".into(), |v| format!("{v} mV"));
    println!(
        "Automatic watering:  {}",
        if s.automatic { "on" } else { "off" }
    );
    println!("Critical level:      {} %", s.critical_pct);
    println!(
        "Watering amount:     {}",
        s.amount_ml.map_or("not set".into(), |v| format!("{v} ml"))
    );
    println!(
        "Flow rate:           {:.1} ml/s",
        f32::from(s.flow_dml) / 10.0
    );
    println!("Soak delay:          {} min", s.soak_min);
    println!("Waterings per day:   {}", s.per_day);
    println!(
        "Calibration:         dry {}, wet {}",
        mv(s.dry_mv),
        mv(s.wet_mv)
    );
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

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn the_command_line_is_consistent() {
        use clap::CommandFactory;
        Cli::command().debug_assert();
    }

    #[test]
    fn flow_rates() {
        assert_eq!(flow_rate("10"), Ok(100));
        assert_eq!(flow_rate("9.96"), Ok(100));
        assert_eq!(flow_rate("1.1"), Ok(11));
        assert!(flow_rate("-1").is_err());
        assert!(flow_rate("fast").is_err());
        assert!(flow_rate("NaN").is_err());
    }
}
