//! Starting with Windows: asked on the first run, and a switch in Settings (Host ADR-005).

use std::fs;
use std::path::PathBuf;
use std::sync::{Mutex, MutexGuard};

use serde::{Deserialize, Serialize};
use tauri::{AppHandle, State};
use tauri_plugin_autostart::ManagerExt;

use crate::diary;
use crate::view::sentence;

/// Windows starts Canopy with this, and then the popup stays closed.
pub const ARGUMENT: &str = "--autostart";

/// The app's own settings, in a file beside the log. The C6 keeps its own.
#[derive(Debug, Default, PartialEq, Serialize, Deserialize)]
#[serde(rename_all = "camelCase", default)]
struct Kept {
    /// The question about starting with Windows was answered.
    autostart_asked: bool,
}

pub struct Settings {
    file: PathBuf,
    kept: Mutex<Kept>,
}

impl Settings {
    /// A missing or damaged file means the defaults: the question comes once more.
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

    fn kept(&self) -> MutexGuard<'_, Kept> {
        self.kept.lock().unwrap_or_else(|e| e.into_inner())
    }

    fn answered(&self) -> std::io::Result<()> {
        let mut kept = self.kept();
        if !kept.autostart_asked {
            kept.autostart_asked = true;
            fs::write(&self.file, serde_json::to_vec_pretty(&*kept)?)?;
        }
        Ok(())
    }
}

/// If Canopy starts with Windows, store where the exe is now: it may have been moved.
/// One switched off in the Task Manager counts as off and stays as it is.
pub fn correct_path(app: &AppHandle) {
    let autostart = app.autolaunch();
    if autostart.is_enabled().unwrap_or(false)
        && let Err(e) = autostart.enable()
    {
        diary::note(format_args!(
            "The path for starting with Windows could not be stored: {e}"
        ));
    }
}

#[derive(Serialize)]
pub struct Autostart {
    on: bool,
    /// Not answered yet.
    ask: bool,
}

#[tauri::command]
pub async fn autostart(app: AppHandle, settings: State<'_, Settings>) -> Result<Autostart, String> {
    let on = app
        .autolaunch()
        .is_enabled()
        .map_err(|e| format!("{}.", sentence(&e.to_string())))?;
    Ok(Autostart {
        on,
        ask: !on && !settings.kept().autostart_asked,
    })
}

#[tauri::command]
pub async fn set_autostart(
    app: AppHandle,
    settings: State<'_, Settings>,
    on: bool,
) -> Result<(), String> {
    let autostart = app.autolaunch();
    let done = if on {
        autostart.enable()
    } else {
        autostart.disable()
    };
    done.map_err(|e| format!("{}.", sentence(&e.to_string())))?;
    settings
        .answered()
        .map_err(|e| format!("The answer could not be stored: {e}."))
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn the_answer_is_kept() {
        let file = std::env::temp_dir().join(format!("canopy-settings-{}", std::process::id()));
        let asked = |s: &Settings| s.kept().autostart_asked;
        let settings = Settings::load(file.clone());
        assert!(!asked(&settings));
        settings.answered().unwrap();
        assert!(asked(&Settings::load(file.clone())));
        // Damaged, or from another version.
        fs::write(&file, b"{\"autost").unwrap();
        assert!(!asked(&Settings::load(file.clone())));
        fs::write(&file, b"{\"other\":1,\"autostartAsked\":true}").unwrap();
        assert!(asked(&Settings::load(file.clone())));
        fs::remove_file(&file).unwrap();
    }
}
