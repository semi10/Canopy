//! Canopy tray app. Phase 0: an empty window proves the Tauri setup builds;
//! tray, BLE and UI arrive in Phase 7.

// No console window on Windows release builds.
#![cfg_attr(not(debug_assertions), windows_subsystem = "windows")]

fn main() {
    tauri::Builder::default()
        .run(tauri::generate_context!())
        .expect("error while running Canopy");
}
