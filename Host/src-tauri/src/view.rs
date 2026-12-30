//! What the pages get to see. The types match `ui/src/lib/link.svelte.ts`.

use std::time::UNIX_EPOCH;

use canopy_ble::link::{Phase, Snapshot};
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
    /// When it arrived, in ms since 1970.
    at: u64,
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
            live: s.live.as_ref().map(|l| LiveView {
                percent: l.status.percent,
                millivolts: l.status.millivolts,
                at: l
                    .at
                    .duration_since(UNIX_EPOCH)
                    .map_or(0, |d| d.as_millis() as u64),
            }),
        }
    }
}

/// Error texts start in lower case, as they usually follow something.
pub fn sentence(text: &str) -> String {
    let mut c = text.chars();
    c.next()
        .map_or(String::new(), |f| f.to_uppercase().chain(c).collect())
}
