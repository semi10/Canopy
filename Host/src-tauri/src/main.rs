//! Canopy tray app. The Rust side keeps the connection to the C6 (`canopy_ble::link`) and
//! sends the pages in `Host/ui` what it knows; they show it and send commands back.

// No console window on Windows release builds.
#![cfg_attr(not(debug_assertions), windows_subsystem = "windows")]

mod view;

use std::time::Duration;

use canopy_ble::link::Bluetooth;
use canopy_ble::{Error, Link};
use canopy_proto::command::{Change, Command};
use serde::Deserialize;
use tauri::{AppHandle, Emitter, Manager, RunEvent, State, WebviewWindowBuilder};
use view::{LinkView, sentence};

/// How long quitting waits for the connection to close, so the C6 has the place free.
const CLOSING: Duration = Duration::from_secs(3);

/// The link, or why it could not start (the log copy cannot be read or written).
struct TheLink(Result<Link, String>);

impl TheLink {
    fn get(&self) -> Result<&Link, String> {
        self.0.as_ref().map_err(Clone::clone)
    }
}

#[tauri::command]
fn link_state(link: State<'_, TheLink>) -> Result<LinkView, String> {
    Ok(LinkView::from(&*link.get()?.state().borrow()))
}

#[tauri::command]
async fn pair(link: State<'_, TheLink>, again: bool) -> Result<(), String> {
    link.get()?.pair(again).await.map_err(|e| match e {
        Error::NotFound => {
            "The Canopy box was not found. Check that it has power and is in the same room.".into()
        }
        // The system can't tell a closed window from another failure (Host ADR-003).
        Error::Pairing(why) => format!(
            "The Canopy box did not accept the pairing. If its blue light is not blinking, \
             press the button three times again. ({why})"
        ),
        e => format!("{}.", sentence(&e.to_string())),
    })
}

#[tauri::command]
async fn retry(link: State<'_, TheLink>) -> Result<(), String> {
    link.get()?.retry().await;
    Ok(())
}

/// What a page can ask the C6 to do.
#[derive(Debug, Clone, Copy, Deserialize)]
#[serde(tag = "do", rename_all = "camelCase")]
enum Action {
    Acknowledge,
    Water,
    Stop,
    Automatic { on: bool },
    ClearSettingsReset,
}

/// Fails with the reason, in words, also when the C6 refused.
#[tauri::command]
async fn act(link: State<'_, TheLink>, action: Action) -> Result<(), String> {
    let command = match action {
        Action::Acknowledge => Command::Acknowledge,
        Action::Water => Command::StartWatering,
        Action::Stop => Command::StopPump,
        Action::Automatic { on } => Command::ChangeSettings(Change {
            automatic: Some(on),
            ..Default::default()
        }),
        Action::ClearSettingsReset => Command::ClearSettingsReset,
    };
    let refusal = match link.get()?.command(command).await {
        Ok(result) => result.refusal(),
        Err(e) => Some(e.to_string()),
    };
    refusal.map_or(Ok(()), |why| Err(format!("{}.", sentence(&why))))
}

fn start_link(app: &AppHandle) -> Result<Link, String> {
    let folder = app
        .path()
        .app_local_data_dir()
        .map_err(|e| sentence(&e.to_string()))?;
    std::fs::create_dir_all(&folder)
        .map_err(|e| format!("The folder {} could not be made: {e}", folder.display()))?;
    let link = Link::start(Bluetooth::default(), &folder.join("log.bin"))
        .map_err(|e| sentence(&e.to_string()))?;
    let mut state = link.state();
    let app = app.clone();
    tauri::async_runtime::spawn(async move {
        while state.changed().await.is_ok() {
            let view = LinkView::from(&*state.borrow_and_update());
            // It fails only while the app is closing.
            let _ = app.emit("link", view);
        }
    });
    Ok(link)
}

fn main() {
    tauri::Builder::default()
        .invoke_handler(tauri::generate_handler![link_state, pair, retry, act])
        .setup(|app| {
            let handle = app.handle().clone();
            // The link needs to be started from within the runtime.
            let link = tauri::async_runtime::block_on(async move { start_link(&handle) });
            app.manage(TheLink(link));
            // Made here and not by Tauri, so no page can ask for the link before it is there.
            for window in &app.config().app.windows {
                WebviewWindowBuilder::from_config(app.handle(), window)?.build()?;
            }
            Ok(())
        })
        .build(tauri::generate_context!())
        .expect("error while starting Canopy")
        .run(|app, event| {
            if let RunEvent::Exit = event
                && let Ok(link) = app.state::<TheLink>().get()
            {
                let _ = tauri::async_runtime::block_on(async {
                    tokio::time::timeout(CLOSING, link.stop()).await
                });
            }
        });
}
