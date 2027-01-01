//! What the app itself remembers, in a file beside the log copy. The C6 keeps its own
//! settings.

use std::fs;
use std::path::PathBuf;
use std::sync::{Mutex, MutexGuard};

use serde::{Deserialize, Serialize};

use crate::ac::Ac;

#[derive(Debug, Clone, Default, PartialEq, Serialize, Deserialize)]
#[serde(rename_all = "camelCase", default)]
pub struct Kept {
    /// The question about starting with Windows was answered.
    pub autostart_asked: bool,
    /// What the AC was last sent (System ADR-008).
    pub ac: Ac,
}

pub struct Settings {
    file: PathBuf,
    kept: Mutex<Kept>,
}

impl Settings {
    /// A missing or damaged file means the defaults.
    pub fn load(file: PathBuf) -> Self {
        let kept = fs::read(&file)
            .ok()
            .and_then(|text| serde_json::from_slice(&text).ok())
            .unwrap_or_default();
        Self {
            file,
            kept: Mutex::new(kept),
        }
    }

    pub fn kept(&self) -> MutexGuard<'_, Kept> {
        self.kept.lock().unwrap_or_else(|e| e.into_inner())
    }

    /// If it cannot be stored, it still holds until the app ends.
    pub fn change(&self, change: impl FnOnce(&mut Kept)) -> std::io::Result<()> {
        let mut kept = self.kept();
        let before = kept.clone();
        change(&mut kept);
        if *kept != before {
            fs::write(&self.file, serde_json::to_vec_pretty(&*kept)?)?;
        }
        Ok(())
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::ac::Mode;

    #[test]
    fn what_changed_is_kept() {
        let file = std::env::temp_dir().join(format!("canopy-settings-{}", std::process::id()));
        let load = || Settings::load(file.clone()).kept().clone();
        assert_eq!(load(), Kept::default());
        let settings = Settings::load(file.clone());
        settings.change(|k| k.autostart_asked = true).unwrap();
        settings.change(|k| k.ac.mode = Mode::Heat).unwrap();
        assert!(load().autostart_asked);
        assert_eq!(load().ac.mode, Mode::Heat);
        // Damaged.
        fs::write(&file, b"{\"autost").unwrap();
        assert_eq!(load(), Kept::default());
        // From an older version, and from a newer one.
        fs::write(&file, b"{\"autostartAsked\":true}").unwrap();
        assert!(load().autostart_asked);
        assert_eq!(load().ac, Ac::default());
        fs::write(&file, b"{\"other\":1,\"autostartAsked\":true}").unwrap();
        assert!(load().autostart_asked);
        fs::remove_file(&file).unwrap();
    }
}
