//! Log transfer and log records (`System/PROTOCOL.md`, Log transfer and Log record).

use crate::{DecodeError, VERSION, check, command::Code, u16_at, u32_at};

pub const RECORD_LEN: usize = 16;
/// A record as it is in the C6's flash. Kept in this form, so it can be compared.
pub type RawRecord = [u8; RECORD_LEN];

/// Ask for the records from a sequence number on; `count` 0 = all.
pub fn fetch(number: u8, from: u32, count: u32) -> Vec<u8> {
    let mut b = vec![VERSION, number, 1, 0];
    b.extend(from.to_le_bytes());
    b.extend(count.to_le_bytes());
    b
}

/// End the running transfer.
pub fn cancel(number: u8) -> Vec<u8> {
    let mut b = fetch(number, 0, 0);
    b[2] = 2;
    b
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub enum LogMessage {
    Batch {
        number: u8,
        records: Vec<RawRecord>,
    },
    End {
        number: u8,
        code: Code,
        sent: u32,
        /// The newest the C6 holds; `None`: its log is empty.
        newest: Option<u32>,
    },
}

impl LogMessage {
    pub fn decode(b: &[u8]) -> Result<Self, DecodeError> {
        check(b, 4)?;
        let number = b[1];
        if b[2] != 0 {
            check(b, 12)?;
            return Ok(Self::End {
                number,
                code: Code(b[3]),
                sent: u32_at(b, 4),
                newest: Some(u32_at(b, 8)).filter(|&v| v != 0),
            });
        }
        let len = usize::from(b[3]) * RECORD_LEN;
        check(b, 4 + len)?;
        let records = b[4..4 + len].as_chunks::<RECORD_LEN>().0.to_vec();
        Ok(Self::Batch { number, records })
    }
}

/// CRC-16/CCITT-FALSE.
pub fn crc16(b: &[u8]) -> u16 {
    b.iter().fold(0xffff, |crc, &x| {
        (0..8).fold(crc ^ u16::from(x) << 8, |c, _| {
            if c & 0x8000 != 0 {
                c << 1 ^ 0x1021
            } else {
                c << 1
            }
        })
    })
}

/// A record read out. What `data` means depends on the type: see [`Record::describe`].
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct Record {
    pub seq: u32,
    pub time: Time,
    pub data: u32,
    pub kind: u8,
    pub flags: u8,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum Time {
    /// Unix seconds UTC.
    Clock(u32),
    /// The clock was not set yet: seconds since that boot.
    SinceBoot(u32),
}

impl Record {
    /// `None` if the CRC is wrong.
    pub fn decode(b: &RawRecord) -> Option<Self> {
        if crc16(&b[..14]) != u16_at(b, 14) {
            return None;
        }
        let (time, flags) = (u32_at(b, 4), b[13]);
        Some(Self {
            seq: u32_at(b, 0),
            time: if flags & 1 != 0 {
                Time::SinceBoot(time)
            } else {
                Time::Clock(time)
            },
            data: u32_at(b, 8),
            kind: b[12],
            flags,
        })
    }

    /// The moisture of a sample: raw mV (`None`: the read failed) and % (`None`: no valid %).
    pub fn sample(&self) -> Option<(Option<u16>, Option<u8>)> {
        let [lo, hi, pct, valid] = self.data.to_le_bytes();
        (self.kind == 1).then(|| {
            (
                Some(u16::from_le_bytes([lo, hi])).filter(|&v| v != 0),
                (valid & 1 != 0).then_some(pct),
            )
        })
    }

    /// What happened, in words.
    pub fn describe(&self) -> String {
        const SETTINGS: [&str; 6] = [
            "automatic watering",
            "critical level (%)",
            "watering amount (ml)",
            "flow rate (0.1 ml/s)",
            "soak delay (min)",
            "waterings per day",
        ];
        let [first, _, lo, hi] = self.data.to_le_bytes();
        let value = u16::from_le_bytes([lo, hi]);
        let who = match self.data {
            0 => "by the C6",
            1 => "by the button",
            2 => "by the Host",
            3 => "by the console",
            _ => "by another cause",
        };
        match self.kind {
            1 => {
                let (mv, pct) = self.sample().unwrap_or_default();
                let reading = match (pct, mv) {
                    (Some(p), Some(mv)) => format!("{p} % ({mv} mV)"),
                    (_, Some(mv)) => format!("no % ({mv} mV)"),
                    _ => "the read failed".into(),
                };
                let status = match self.flags >> 1 & 7 {
                    1 => "no watering needed",
                    2 => "watering triggered",
                    3 => "automatic watering not ready",
                    4 => "daily limit reached",
                    5 => "watering OK",
                    6 => "WATERING FAILED, fault raised",
                    _ => "no status",
                };
                format!("{reading}: {status}")
            }
            2 => format!(
                "started ({})",
                match self.data {
                    1 => "power-on",
                    2 => "software restart",
                    3 => "crash",
                    4 => "watchdog",
                    5 => "brownout",
                    6 => "external reset or USB",
                    _ => "other reset",
                }
            ),
            3 => format!("clock set, {} s after the start", self.data),
            4 => format!("clock moved {:+} s", self.data.cast_signed()),
            5 => format!(
                "{} set to {value}",
                SETTINGS.get(usize::from(first)).unwrap_or(&"a setting")
            ),
            6 => {
                let point = if first == 0 { "dry" } else { "wet" };
                match value {
                    0 => format!("{point} point cleared"),
                    mv => format!("{point} point set to {mv} mV"),
                }
            }
            7 => format!("manual watering started {who}"),
            8 => format!("manual watering ended {who}"),
            9 => "automatic watering done".into(),
            10 => format!("automatic watering stopped early {who}"),
            11 => "daily-limit warning raised".into(),
            12 => "daily-limit warning cleared".into(),
            13 => format!("fault acknowledged {who}"),
            14 => "the pump's guard stopped a run late".into(),
            15 => "the pump did not start".into(),
            16 => "watering state lost, fault raised".into(),
            17 => "settings reset".into(),
            64 => "log erased".into(),
            65 => format!("test record {}", self.data),
            k => format!("type {k}, data {}", self.data),
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    // The example messages are the same as in FW/test/host/test_ble_log.c: change both
    // together.
    const SAMPLE: RawRecord = [
        7, 0, 0, 0, 0x62, 0x99, 0x32, 0x6b, 0xa6, 0x06, 47, 1, 1, 0x02, 0x81, 0x35,
    ];

    #[test]
    fn requests() {
        assert_eq!(
            fetch(5, 16_909_060, 100),
            [1, 5, 1, 0, 4, 3, 2, 1, 100, 0, 0, 0]
        );
        assert_eq!(cancel(6)[..3], [1, 6, 2]);
    }

    #[test]
    fn answers() {
        let mut b = vec![1, 5, 0, 2];
        b.extend(SAMPLE);
        b.extend(SAMPLE);
        assert_eq!(
            LogMessage::decode(&b),
            Ok(LogMessage::Batch {
                number: 5,
                records: vec![SAMPLE; 2]
            })
        );
        assert!(LogMessage::decode(&b[..35]).is_err()); // cut short
        assert_eq!(
            LogMessage::decode(&[1, 5, 1, 19, 0x2c, 1, 0, 0, 4, 3, 2, 1]),
            Ok(LogMessage::End {
                number: 5,
                code: Code(19),
                sent: 300,
                newest: Some(16_909_060)
            })
        );
        assert!(LogMessage::decode(&[1, 5, 1, 0]).is_err());
    }

    #[test]
    fn the_crc_is_the_protocols() {
        assert_eq!(crc16(b"123456789"), 0x29b1);
    }

    #[test]
    fn a_sample() {
        let r = Record::decode(&SAMPLE).unwrap();
        assert_eq!((r.seq, r.time), (7, Time::Clock(1_798_478_178)));
        assert_eq!(r.sample(), Some((Some(1702), Some(47))));
        assert_eq!(r.describe(), "47 % (1702 mV): no watering needed");
        let mut bad = SAMPLE;
        bad[0] = 8;
        assert_eq!(Record::decode(&bad), None);
    }

    #[test]
    fn descriptions() {
        let rec = |kind, data| Record {
            seq: 1,
            time: Time::SinceBoot(3),
            data,
            kind,
            flags: 0,
        };
        assert_eq!(rec(1, 1645).describe(), "no % (1645 mV): no status"); // before 5.4
        assert_eq!(
            rec(5, 2 | 200 << 16).describe(),
            "watering amount (ml) set to 200"
        );
        assert_eq!(
            rec(6, 1 | 1645 << 16).describe(),
            "wet point set to 1645 mV"
        );
        assert_eq!(rec(4, u32::MAX).describe(), "clock moved -1 s");
        assert_eq!(rec(200, 9).describe(), "type 200, data 9");
        assert_eq!(rec(2, 1).sample(), None);
    }
}
