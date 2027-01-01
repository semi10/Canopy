//! What the Log page gets to see: this computer's copy of the log, dated and in words. The
//! types match `ui/src/lib/log.ts`.

use canopy_proto::history::{When, date};
use canopy_proto::log::Record;
use serde::Serialize;

#[derive(Debug, Clone, PartialEq, Serialize)]
#[serde(rename_all = "camelCase")]
pub struct Entry {
    seq: u32,
    /// Unix seconds; `None`: the date is unknown, and only `since_start` is there.
    at: Option<u32>,
    since_start: Option<u32>,
    kind: Kind,
    title: String,
    detail: String,
    /// Of a reading.
    percent: Option<u8>,
    millivolts: Option<u16>,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize)]
#[serde(rename_all = "camelCase")]
enum Kind {
    /// An hourly reading after which nothing happened.
    Routine,
    /// A reading that started a watering, or checked one.
    Reading,
    Watering,
    Problem,
    Other,
}

pub fn entries(records: &[Record]) -> Vec<Entry> {
    let entry = |(r, when): (&Record, When)| {
        let (kind, title, detail) = words(r);
        let (millivolts, percent) = r.sample().unwrap_or_default();
        let (at, since_start) = match when {
            When::At(t) => (Some(t), None),
            When::Unknown(s) => (None, Some(s)),
        };
        Entry {
            seq: r.seq,
            at,
            since_start,
            kind,
            title,
            detail,
            percent,
            millivolts,
        }
    };
    records.iter().zip(date(records)).map(entry).collect()
}

/// When the plant was last watered, in Unix seconds.
pub fn last_watered(records: &[Record]) -> Option<u32> {
    let last = records.iter().rposition(|r| words(r).0 == Kind::Watering)?;
    match date(records)[last] {
        When::At(t) => Some(t),
        When::Unknown(_) => None,
    }
}

/// The kind, a title and a detail (`System/PROTOCOL.md`, Log record).
fn words(r: &Record) -> (Kind, String, String) {
    let [which, _, lo, hi] = r.data.to_le_bytes();
    let value = u16::from_le_bytes([lo, hi]);
    let who = match r.data {
        0 => "By Canopy itself",
        1 => "With the button",
        2 => "From a computer",
        3 => "From the USB console",
        _ => "",
    };
    let (kind, title, detail) = match r.kind {
        1 => return reading(r),
        2 => {
            let why = match r.data {
                1 => "The power came on",
                2 => "Restarted by its own software",
                3 => "After a crash",
                4 => "It had stopped responding",
                5 => "The supply voltage dropped",
                6 => "Reset from outside or over USB",
                _ => "",
            };
            let bad = matches!(r.data, 3..=5);
            let kind = if bad { Kind::Problem } else { Kind::Other };
            (kind, "Canopy started", why.into())
        }
        3 => (Kind::Other, "Clock set", String::new()),
        4 => (
            Kind::Other,
            "Clock corrected",
            format!("By {:+} s", r.data.cast_signed()),
        ),
        5 => (Kind::Other, "Settings changed", setting(which, value)),
        6 => {
            let point = if which == 0 { "Dry" } else { "Wet" };
            let detail = match value {
                0 => format!("{point} soil: cleared"),
                mv => format!("{point} soil: {mv} mV"),
            };
            (Kind::Other, "Calibration changed", detail)
        }
        7 => (Kind::Watering, "Watering by hand", who.into()),
        8 if r.data == 0 => (Kind::Other, "Watering finished", String::new()),
        8 => (Kind::Other, "Watering stopped", who.into()),
        9 => (Kind::Watering, "Automatic watering", String::new()),
        10 => (
            Kind::Watering,
            "Automatic watering",
            format!("Stopped early. {who}").trim_end().into(),
        ),
        11 => (
            Kind::Problem,
            "Dry again",
            "Today's waterings are used up".into(),
        ),
        12 => (Kind::Other, "No longer waiting for water", String::new()),
        13 => (Kind::Other, "Problem confirmed", who.into()),
        14 => (
            Kind::Problem,
            "The pump ran too long",
            "Its time limit stopped it".into(),
        ),
        15 => (Kind::Problem, "The pump did not start", String::new()),
        16 => (
            Kind::Problem,
            "Watering history lost",
            "Automatic watering waits until you confirm".into(),
        ),
        17 => (
            Kind::Problem,
            "Settings lost",
            "Back to the defaults".into(),
        ),
        64 => (Kind::Other, "Log erased", String::new()),
        _ => (Kind::Other, "Other record", r.describe()),
    };
    (kind, title.into(), detail)
}

fn reading(r: &Record) -> (Kind, String, String) {
    let status = r.flags >> 1 & 7;
    let name = if status >= 5 { "Check" } else { "Reading" };
    let title = match r.sample() {
        Some((_, Some(percent))) => format!("{name} {percent} %"),
        // Outside the sensor's range (System ADR-010).
        Some((Some(mv), _)) if !(100..=3100).contains(&mv) => {
            format!("{name}: sensor not connected?")
        }
        Some((Some(mv), _)) => format!("{name} {mv} mV"),
        _ => format!("{name} failed"),
    };
    let (kind, detail) = match status {
        1 => (Kind::Routine, "No watering needed"),
        2 => (Kind::Reading, "Watering started"),
        3 => (Kind::Routine, "Automatic watering off or not ready"),
        4 => (Kind::Routine, "Dry, but today's waterings are used up"),
        5 => (Kind::Reading, "Watering worked"),
        6 => (Kind::Problem, "Watering did not work"),
        _ => (Kind::Routine, ""),
    };
    (kind, title, detail.into())
}

fn setting(id: u8, value: u16) -> String {
    match (id, value) {
        (0, 0) => "Automatic watering off".into(),
        (0, _) => "Automatic watering on".into(),
        (1, v) => format!("Critical level {v} %"),
        (2, 0) => "Watering amount cleared".into(),
        (2, v) => format!("Watering amount {v} ml"),
        (3, v) => format!("Flow rate {}.{} ml/s", v / 10, v % 10),
        (4, v) => format!("Soak time {v} min"),
        (5, v) => format!("Waterings per day {v}"),
        (id, v) => format!("Setting {id}: {v}"),
    }
}

#[cfg(test)]
mod tests {
    use canopy_proto::log::Time;

    use super::*;

    fn rec(seq: u32, kind: u8, data: u32, status: u8) -> Record {
        Record {
            seq,
            time: Time::Clock(1_800_000_000 + seq),
            data,
            kind,
            flags: status << 1,
        }
    }

    #[test]
    fn records_in_words() {
        let check = |r: Record, kind, title: &str, detail: &str| {
            assert_eq!(words(&r), (kind, title.into(), detail.into()));
        };
        let soil = 1702 | 47 << 16 | 1 << 24;
        check(
            rec(1, 1, soil, 1),
            Kind::Routine,
            "Reading 47 %",
            "No watering needed",
        );
        check(
            rec(1, 1, soil, 6),
            Kind::Problem,
            "Check 47 %",
            "Watering did not work",
        );
        check(
            rec(1, 1, 1702, 3),
            Kind::Routine,
            "Reading 1702 mV",
            "Automatic watering off or not ready",
        );
        check(rec(1, 1, 0, 0), Kind::Routine, "Reading failed", "");
        check(
            rec(1, 1, 3, 0),
            Kind::Routine,
            "Reading: sensor not connected?",
            "",
        );
        check(
            rec(1, 5, 3 | 105 << 16, 0),
            Kind::Other,
            "Settings changed",
            "Flow rate 10.5 ml/s",
        );
        check(
            rec(1, 10, 1, 0),
            Kind::Watering,
            "Automatic watering",
            "Stopped early. With the button",
        );
        check(
            rec(1, 2, 3, 0),
            Kind::Problem,
            "Canopy started",
            "After a crash",
        );
    }

    #[test]
    fn finds_the_last_watering() {
        let log = [
            rec(1, 7, 2, 0),
            rec(2, 8, 0, 0),
            rec(3, 9, 0, 0),
            rec(4, 1, 0, 5),
        ];
        assert_eq!(last_watered(&log), Some(1_800_000_003));
        assert_eq!(last_watered(&log[..2]), Some(1_800_000_001));
        assert_eq!(last_watered(&log[3..]), None);
    }
}
