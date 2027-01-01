//! What the pages get to see. The types match `ui/src/lib/link.svelte.ts`.

use std::time::UNIX_EPOCH;

use canopy_ble::link::{Live, Phase, Snapshot};
use canopy_proto::command::Code;
use canopy_proto::status::{Flags, Pump};
use serde::Serialize;

#[derive(Debug, Clone, Serialize)]
#[serde(rename_all = "camelCase")]
pub struct LinkView {
    phase: &'static str,
    refused: bool,
    problem: Option<String>,
    log_newest: u32,
    live: Option<LiveView>,
}

#[derive(Debug, Clone, Serialize)]
#[serde(rename_all = "camelCase")]
struct LiveView {
    percent: Option<u8>,
    millivolts: Option<u16>,
    /// When it arrived, in ms since 1970. The times below count from here.
    at: u64,
    flags: Vec<&'static str>,
    /// Why automatic watering is not ready; empty = ready.
    blockers: Vec<&'static str>,
    pump: &'static str,
    pump_elapsed_ms: u32,
    pump_planned_ms: u32,
    next_hourly_s: u16,
    check_s: Option<u16>,
    automatic: bool,
    critical: u8,
    amount_ml: Option<u16>,
    /// In 0.1 ml/s.
    flow_dml: u16,
    soak_min: u16,
    per_day: u8,
    dry_mv: Option<u16>,
    wet_mv: Option<u16>,
    /// The last calibration the C6 finished; the number changes with each.
    calibration: CalibrationView,
}

#[derive(Debug, Clone, Serialize)]
#[serde(rename_all = "camelCase")]
struct CalibrationView {
    number: u8,
    /// Why it was refused; `None`: it was not.
    refusal: Option<String>,
    millivolts: Option<u16>,
    spread_mv: u16,
}

/// The names of the flags the pages show.
const FLAGS: [(u16, &str); 8] = [
    (Flags::NOT_CALIBRATED, "notCalibrated"),
    (Flags::OUT_OF_RANGE, "outOfRange"),
    (Flags::NO_READING, "noReading"),
    (Flags::FAULT, "fault"),
    (Flags::LIMIT_WARNING, "limitWarning"),
    (Flags::SETTINGS_RESET, "settingsReset"),
    (Flags::LOG_UNAVAILABLE, "logUnavailable"),
    (Flags::CAL_RUNNING, "calibrating"),
];

/// The names of the blockers, by bit (`System/PROTOCOL.md`, Not ready).
const BLOCKERS: [&str; 7] = [
    "off",
    "noAmount",
    "notCalibrated",
    "outOfRange",
    "fault",
    "dailyLimit",
    "busy",
];

impl From<&Live> for LiveView {
    fn from(l: &Live) -> Self {
        let (st, se) = (&l.status, &l.settings);
        Self {
            percent: st.percent,
            millivolts: st.millivolts,
            at: l
                .at
                .duration_since(UNIX_EPOCH)
                .map_or(0, |d| d.as_millis() as u64),
            flags: FLAGS
                .iter()
                .filter(|(bit, _)| st.flags.has(*bit))
                .map(|(_, name)| *name)
                .collect(),
            blockers: BLOCKERS
                .iter()
                .enumerate()
                .filter(|(i, _)| st.blockers.0 & (1 << i) != 0)
                .map(|(_, name)| *name)
                .collect(),
            pump: match st.pump {
                Pump::Off => "off",
                Pump::Automatic => "automatic",
                Pump::Manual => "manual",
                Pump::Other => "other",
            },
            pump_elapsed_ms: u32::from(st.pump_elapsed_ds) * 100,
            pump_planned_ms: u32::from(st.pump_planned_ds) * 100,
            next_hourly_s: st.next_hourly_s,
            check_s: st.check_s,
            automatic: se.automatic,
            critical: se.critical_pct,
            amount_ml: se.amount_ml,
            flow_dml: se.flow_dml,
            soak_min: se.soak_min,
            per_day: se.per_day,
            dry_mv: se.dry_mv,
            wet_mv: se.wet_mv,
            calibration: CalibrationView {
                number: st.cal_count,
                refusal: (st.cal_code != 0).then(|| sentence(&Code(st.cal_code).text())),
                millivolts: st.cal_mv,
                spread_mv: st.cal_spread_mv,
            },
        }
    }
}

impl From<&Snapshot> for LinkView {
    fn from(s: &Snapshot) -> Self {
        Self {
            phase: match s.phase {
                Phase::Searching => "searching",
                Phase::NotPaired => "notPaired",
                Phase::Connecting => "connecting",
                Phase::Connected => "connected",
            },
            refused: s.refused,
            problem: s.problem.as_deref().map(sentence),
            log_newest: s.log_newest,
            live: s.live.as_ref().map(LiveView::from),
        }
    }
}

/// Error texts start in lower case, as they usually follow something.
pub fn sentence(text: &str) -> String {
    let mut c = text.chars();
    c.next()
        .map_or(String::new(), |f| f.to_uppercase().chain(c).collect())
}
