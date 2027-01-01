//! When the records of a log were made (System ADR-012). After a power cut the C6 has no
//! clock until a client sets it: until then its records carry the seconds since that start,
//! and the start's first *time set* record tells when that was.

use crate::log::{Record, Time};

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum When {
    /// Unix seconds UTC.
    At(u32),
    /// The clock was never set before the next power cut: only the seconds since that start
    /// are known.
    Unknown(u32),
}

const BOOT: u8 = 2;
const TIME_SET: u8 = 3;

/// The time of each record. They must be in the log's order, oldest first.
pub fn date(records: &[Record]) -> Vec<When> {
    // A missing number may have been a boot record, so nothing is carried over a gap.
    records
        .chunk_by(|a, b| b.kind != BOOT && b.seq == a.seq.wrapping_add(1))
        .flat_map(|one_start| {
            let started = one_start.iter().find_map(|r| match r.time {
                Time::Clock(t) if r.kind == TIME_SET => t.checked_sub(r.data),
                _ => None,
            });
            one_start.iter().map(move |r| match (r.time, started) {
                (Time::Clock(t), _) => When::At(t),
                (Time::SinceBoot(s), Some(started)) => When::At(started.saturating_add(s)),
                (Time::SinceBoot(s), None) => When::Unknown(s),
            })
        })
        .collect()
}

/// Unix seconds as a UTC date and time.
pub fn utc(t: u32) -> String {
    let (days, s) = (t / 86400, t % 86400);
    // Civil date from days since 1970-01-01, counting years from March.
    let z = days + 719_468;
    let (era, doe) = (z / 146_097, z % 146_097);
    let yoe = (doe - doe / 1460 + doe / 36_524 - doe / 146_096) / 365;
    let doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    let mp = (5 * doy + 2) / 153;
    let day = doy - (153 * mp + 2) / 5 + 1;
    let month = if mp < 10 { mp + 3 } else { mp - 9 };
    let year = yoe + era * 400 + u32::from(month <= 2);
    format!(
        "{year}-{month:02}-{day:02} {:02}:{:02}:{:02} UTC",
        s / 3600,
        s / 60 % 60,
        s % 60
    )
}

#[cfg(test)]
mod tests {
    use super::*;
    use When::{At, Unknown};

    fn rec(seq: u32, kind: u8, time: Time, data: u32) -> Record {
        Record {
            seq,
            time,
            data,
            kind,
            flags: 0,
        }
    }

    #[test]
    fn records_from_before_the_clock_was_set_are_dated_from_it() {
        use Time::{Clock, SinceBoot};
        let log = [
            rec(1, BOOT, SinceBoot(0), 1),
            rec(2, 1, SinceBoot(3600), 0),
            rec(3, TIME_SET, Clock(1_800_005_000), 5000),
            rec(4, 1, Clock(1_800_007_200), 0),
            // A start without any time set, cut off by the next power cut.
            rec(5, BOOT, SinceBoot(0), 1),
            rec(6, 1, SinceBoot(3600), 0),
            // A start that kept the clock.
            rec(7, BOOT, Clock(1_800_100_000), 2),
        ];
        assert_eq!(
            date(&log),
            [
                At(1_800_000_000),
                At(1_800_003_600),
                At(1_800_005_000),
                At(1_800_007_200),
                Unknown(0),
                Unknown(3600),
                At(1_800_100_000),
            ]
        );
        assert_eq!(date(&[]), []);
    }

    #[test]
    fn a_gap_may_hide_another_start() {
        let log = [
            rec(1, BOOT, Time::SinceBoot(0), 1),
            rec(3, 1, Time::SinceBoot(60), 0),
            rec(4, TIME_SET, Time::Clock(1_800_000_100), 100),
        ];
        assert_eq!(
            date(&log),
            [Unknown(0), At(1_800_000_060), At(1_800_000_100)]
        );
    }

    #[test]
    fn unix_seconds_as_a_date() {
        assert_eq!(utc(0), "1970-01-01 00:00:00 UTC");
        assert_eq!(utc(951_782_400), "2000-02-29 00:00:00 UTC");
        assert_eq!(utc(1_798_478_178), "2026-12-28 17:16:18 UTC");
        assert_eq!(utc(1_798_761_599), "2026-12-31 23:59:59 UTC");
    }
}
