//! Starting with Windows: asked on the first run, and a switch in Settings (Host ADR-005).

use serde::Serialize;
use tauri::{AppHandle, State};
use tauri_plugin_autostart::ManagerExt;

use crate::diary;
use crate::settings::Settings;
use crate::view::sentence;

/// Windows starts Canopy with this, and then the popup stays closed.
pub const ARGUMENT: &str = "--autostart";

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
        .change(|kept| kept.autostart_asked = true)
        .map_err(|e| format!("The answer could not be stored: {e}."))
}
