//! What the app did and when, for tracing a problem afterwards: a text file beside the log
//! copy, read by people only (Host ADR-008). It never leaves this computer.

use std::fmt::Display;
use std::fs::{self, File, OpenOptions};
use std::io::Write;
use std::path::{Path, PathBuf};
use std::sync::{Mutex, OnceLock};
use std::time::{SystemTime, UNIX_EPOCH};

use canopy_ble::link::{Phase, Snapshot};
use canopy_proto::history::utc;

/// A full file becomes `diary.old.txt`, in place of the one before: 1 MB for both.
const FULL: u64 = 500_000;

struct Diary {
    path: PathBuf,
    file: File,
    length: u64,
}

impl Diary {
    fn open(path: &Path) -> std::io::Result<Self> {
        let file = OpenOptions::new().create(true).append(true).open(path)?;
        Ok(Self {
            path: path.to_owned(),
            length: file.metadata()?.len(),
            file,
        })
    }

    fn add(&mut self, line: &str) -> std::io::Result<()> {
        if self.length >= FULL {
            // A copy, as Windows may not let an open file be renamed.
            fs::copy(&self.path, self.path.with_extension("old.txt"))?;
            self.file.set_len(0)?;
            self.length = 0;
        }
        self.file.write_all(line.as_bytes())?;
        self.length += line.len() as u64;
        Ok(())
    }
}

static DIARY: OnceLock<Mutex<Diary>> = OnceLock::new();

/// Start it in this folder. Without it the app works as usual, and [`note`] does nothing.
pub fn start(folder: &Path) {
    if let Ok(diary) = Diary::open(&folder.join("diary.txt")) {
        let _ = DIARY.set(Mutex::new(diary));
    }
    let usual = std::panic::take_hook();
    std::panic::set_hook(Box::new(move |info| {
        note(format_args!("Crash: {info}"));
        usual(info);
    }));
}

pub fn note(what: impl Display) {
    if let Some(diary) = DIARY.get() {
        let now = SystemTime::now()
            .duration_since(UNIX_EPOCH)
            .map_or(0, |t| t.as_secs() as u32);
        // One line each, whatever an error text holds.
        let what = what.to_string().replace(['\r', '\n'], " ");
        let mut diary = diary.lock().unwrap_or_else(|e| e.into_inner());
        // Nowhere to report a failure.
        let _ = diary.add(&format!("{}  {what}\n", utc(now)));
    }
}

/// The connection's part of a state, to note it when it changes.
#[derive(PartialEq)]
pub struct Connection(Phase, bool, Option<String>);

impl From<&Snapshot> for Connection {
    fn from(s: &Snapshot) -> Self {
        Self(s.phase, s.refused, s.problem.clone())
    }
}

impl Display for Connection {
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        write!(f, "Connection: {:?}", self.0)?;
        if self.1 {
            write!(f, ", the C6 refuses this computer")?;
        }
        if let Some(problem) = &self.2 {
            write!(f, " ({problem})")?;
        }
        Ok(())
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn a_full_diary_makes_room() {
        let dir = std::env::temp_dir().join(format!("canopy-diary-{}", std::process::id()));
        fs::create_dir_all(&dir).unwrap();
        let path = dir.join("diary.txt");
        let mut diary = Diary::open(&path).unwrap();
        diary.add("one\n").unwrap();
        drop(diary);
        // It goes on where it was.
        let mut diary = Diary::open(&path).unwrap();
        diary.add("two\n").unwrap();
        assert_eq!(fs::read_to_string(&path).unwrap(), "one\ntwo\n");
        diary.add(&"x".repeat(FULL as usize)).unwrap();
        diary.add("three\n").unwrap();
        assert_eq!(fs::read_to_string(&path).unwrap(), "three\n");
        let old = fs::read_to_string(dir.join("diary.old.txt")).unwrap();
        assert!(old.starts_with("one\ntwo\nx"));
        fs::remove_dir_all(&dir).unwrap();
    }
}
