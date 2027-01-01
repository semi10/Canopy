//! Canopy tray app. The Rust side keeps the connection to the C6 (`canopy_ble::link`) and
//! sends the pages in `Host/ui` what it knows; they show it and send commands back.

// No console window on Windows release builds.
#![cfg_attr(not(debug_assertions), windows_subsystem = "windows")]

mod ac;
mod diary;
mod icon;
mod log_view;
mod popup;
mod settings;
mod startup;
mod toast;
mod tray;
mod view;

use std::path::{Path, PathBuf};
use std::time::Duration;

use canopy_ble::link::{Bluetooth, Phase};
use canopy_ble::{Error, Link, log_store};
use canopy_proto::command::{Change, Command};
use canopy_proto::log::Record;
use serde::{Deserialize, Serialize};
use tauri::{
    AppHandle, Emitter, Manager, RunEvent, State, WebviewUrl, WebviewWindowBuilder, WindowEvent,
};
use tray::Tray;
use view::{LinkView, sentence};

/// How long quitting waits for the connection to close, so the C6 has the place free.
const CLOSING: Duration = Duration::from_secs(3);

/// Started with this, Canopy shows a notification, to see that the system lets it.
const TEST_TOAST: &str = "--test-toast";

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
#[serde(tag = "do", rename_all = "camelCase", rename_all_fields = "camelCase")]
enum Action {
    Acknowledge,
    Water,
    Stop,
    Automatic {
        on: bool,
    },
    /// Only the ones given change.
    Settings {
        critical: Option<u8>,
        amount_ml: Option<u16>,
        flow_dml: Option<u16>,
        soak_min: Option<u16>,
        per_day: Option<u8>,
    },
    Calibrate {
        wet: bool,
    },
    FlowRun,
    ClearSettingsReset,
    ReformatLog,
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
        Action::Settings {
            critical,
            amount_ml,
            flow_dml,
            soak_min,
            per_day,
        } => Command::ChangeSettings(Change {
            automatic: None,
            critical_pct: critical,
            amount_ml,
            flow_dml,
            soak_min,
            per_day,
        }),
        Action::Calibrate { wet } => Command::Calibrate { wet },
        Action::FlowRun => Command::FlowRun,
        Action::ClearSettingsReset => Command::ClearSettingsReset,
        Action::ReformatLog => Command::ReformatLog,
    };
    order(&link, command, &format!("{action:?}")).await
}

/// Have the C6 do `command`; `what` names it in the diary.
async fn order(link: &TheLink, command: Command, what: &str) -> Result<(), String> {
    let refusal = match link.get()?.command(command).await {
        Ok(result) => result.refusal(),
        Err(e) => Some(e.to_string()),
    };
    refusal.map_or(Ok(()), |why| {
        diary::note(format_args!("Not done: {what} ({why})"));
        Err(format!("{}.", sentence(&why)))
    })
}

/// The copy of the log, which the link adds to.
struct LogFile(PathBuf);

impl LogFile {
    fn read(&self) -> Result<Vec<Record>, String> {
        log_store::read(&self.0).map_err(|e| format!("{}.", sentence(&e.to_string())))
    }
}

#[tauri::command]
async fn log_entries(log: State<'_, LogFile>) -> Result<Vec<log_view::Entry>, String> {
    Ok(log_view::entries(&log.read()?))
}

#[tauri::command]
async fn last_watered(log: State<'_, LogFile>) -> Result<Option<u32>, String> {
    Ok(log_view::last_watered(&log.read()?))
}

/// The tabs of the larger window, by the names its page uses.
#[derive(Debug, Clone, Copy, Deserialize, Serialize)]
#[serde(rename_all = "camelCase")]
enum Tab {
    Log,
    Settings,
}

/// Open the larger window at a tab, or bring it to the front. On Windows a window cannot be
/// made from within an ordinary command or a menu event, only from async code.
fn open_larger_window(app: &AppHandle, tab: Tab) -> tauri::Result<()> {
    if let Some(window) = app.get_webview_window("window") {
        window.emit("tab", tab)?;
        window.unminimize()?;
        return window.set_focus();
    }
    let page = match tab {
        Tab::Log => "index.html#log",
        Tab::Settings => "index.html#settings",
    };
    WebviewWindowBuilder::new(app, "window", WebviewUrl::App(page.into()))
        .title("Canopy: log and settings")
        .inner_size(620.0, 640.0)
        .min_inner_size(420.0, 400.0)
        .build()?;
    Ok(())
}

#[tauri::command]
async fn open_window(app: AppHandle, tab: Tab) -> Result<(), String> {
    open_larger_window(&app, tab).map_err(|e| sentence(&e.to_string()))
}

/// The popup's contents have this height: make it fit.
#[tauri::command]
async fn fit_popup(app: AppHandle, height: f64) {
    popup::fit(&app, height);
}

/// The user clicked or typed in the popup.
#[tauri::command]
async fn popup_used(app: AppHandle) {
    popup::used(&app);
}

#[tauri::command]
async fn close_popup(app: AppHandle) {
    popup::close(&app, "Esc");
}

/// Started with these arguments, or started again with them while already running.
fn started(app: &AppHandle, arguments: &[String]) {
    let has = |argument: &str| arguments.iter().any(|a| a == argument);
    if has(TEST_TOAST) {
        toast::show(app, toast::Toast::Test);
    } else if !has(startup::ARGUMENT) {
        // Started by hand: without it nothing would seem to happen, as Windows keeps new
        // tray icons out of sight.
        popup::open_at_start(app);
    }
}

/// The app's own folder: the copy of the log and the app's settings.
fn data_folder(app: &AppHandle) -> Result<PathBuf, String> {
    let folder = app
        .path()
        .app_local_data_dir()
        .map_err(|e| sentence(&e.to_string()))?;
    std::fs::create_dir_all(&folder)
        .map_err(|e| format!("The folder {} could not be made: {e}", folder.display()))?;
    Ok(folder)
}

fn start_link(app: &AppHandle, folder: &Path, mut tray: Tray) -> Result<Link, String> {
    let log = folder.join("log.bin");
    app.manage(LogFile(log.clone()));
    let link = match Link::start(Bluetooth::default(), &log) {
        // The C6 has the records: a damaged copy must not keep the app from working.
        Err(Error::LogFile(_)) => {
            diary::note("The log copy is damaged: put aside, a new one starts");
            log_store::put_aside(&log).and_then(|_| Link::start(Bluetooth::default(), &log))
        }
        started => started,
    }
    .map_err(|e| sentence(&e.to_string()))?;
    let mut state = link.state();
    let app = app.clone();
    let mut watch = toast::Watch::default();
    tauri::async_runtime::spawn(async move {
        let mut noted = None;
        loop {
            tokio::select! {
                changed = state.changed() => if changed.is_err() { break },
                // Only the tooltip follows from it.
                _ = async { app.state::<ac::Changed>().0.notified().await } => {}
            }
            let ac = app.state::<settings::Settings>().kept().ac;
            let now = state.borrow_and_update().clone();
            let connection = diary::Connection::from(&now);
            if noted.as_ref() != Some(&connection) {
                diary::note(&connection);
                noted = Some(connection);
            }
            tray.show(&now, &ac);
            for problem in watch.new_problems(&now) {
                toast::show(&app, problem);
            }
            let view = LinkView::from(&now);
            // It fails only while the app is closing.
            let _ = app.emit("link", view);
        }
        // The link ended: Canopy is quitting, or it failed. Then the last values must not
        // stay as if they were still true.
        let mut last = state.borrow().clone();
        last.phase = Phase::Searching;
        last.problem =
            Some("Canopy's connection stopped working: quit Canopy and start it again".into());
        diary::note("The connection task ended");
        tray.show(&last, &ac::Ac::default());
        let _ = app.emit("link", LinkView::from(&last));
    });
    Ok(link)
}

fn main() {
    tauri::Builder::default()
        // First, as it asks: starting Canopy again opens the running one.
        .plugin(tauri_plugin_single_instance::init(|app, arguments, _| {
            let options = arguments.get(1..).unwrap_or_default();
            diary::note(format_args!("Started again {options:?}"));
            started(app, &arguments)
        }))
        .plugin(tauri_plugin_notification::init())
        .plugin(
            tauri_plugin_autostart::Builder::new()
                .app_name("Canopy")
                .arg(startup::ARGUMENT)
                .build(),
        )
        .manage(popup::Popup::default())
        .invoke_handler(tauri::generate_handler![
            link_state,
            pair,
            retry,
            act,
            ac::ac,
            ac::ac_send,
            log_entries,
            last_watered,
            open_window,
            fit_popup,
            close_popup,
            popup_used,
            startup::autostart,
            startup::set_autostart
        ])
        .setup(|app| {
            let handle = app.handle().clone();
            let tray = Tray::new(&handle)?;
            let folder = data_folder(&handle);
            if let Ok(folder) = &folder {
                diary::start(folder);
                let options: Vec<_> = std::env::args().skip(1).collect();
                let version = &handle.package_info().version;
                diary::note(format_args!("Canopy {version} starts {options:?}"));
            }
            let settings = folder.clone().unwrap_or_default().join("settings.json");
            app.manage(settings::Settings::load(settings));
            app.manage(ac::Changed::default());
            startup::correct_path(&handle);
            toast::prepare(&handle);
            // The link needs to be started from within the runtime.
            let link = tauri::async_runtime::block_on(async move {
                folder.and_then(|folder| start_link(&handle, &folder, tray))
            });
            app.manage(TheLink(link));
            // Made here and not by Tauri, so no page can ask for the link before it is there.
            for window in &app.config().app.windows {
                let popup = WebviewWindowBuilder::from_config(app.handle(), window)?;
                // GTK does not let even the program resize a fixed window.
                #[cfg(target_os = "linux")]
                let popup = popup.resizable(true);
                popup.build()?;
            }
            started(app.handle(), &std::env::args().collect::<Vec<_>>());
            Ok(())
        })
        .on_window_event(|window, event| {
            if window.label() == popup::LABEL {
                match event {
                    WindowEvent::Focused(false) => popup::left(window.app_handle()),
                    WindowEvent::CloseRequested { api, .. } => {
                        api.prevent_close();
                        popup::close(window.app_handle(), "the system asked");
                    }
                    _ => {}
                }
            }
        })
        .build(tauri::generate_context!())
        .expect("error while starting Canopy")
        .run(|app, event| match event {
            // Only Quit ends the app (it gives a code), not closing the last window.
            RunEvent::ExitRequested {
                code: None, api, ..
            } => api.prevent_exit(),
            RunEvent::Exit => {
                diary::note("Quitting");
                if let Ok(link) = app.state::<TheLink>().get() {
                    let _ = tauri::async_runtime::block_on(async {
                        tokio::time::timeout(CLOSING, link.stop()).await
                    });
                }
            }
            _ => {}
        });
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn the_pages_actions_are_understood() {
        // As `Action` in `ui/src/lib/link.svelte.ts` writes them.
        let read = |s: &str| serde_json::from_str::<Action>(s).unwrap();
        assert!(matches!(
            read(r#"{"do":"settings","amountMl":100,"flowDml":25}"#),
            Action::Settings {
                critical: None,
                amount_ml: Some(100),
                flow_dml: Some(25),
                soak_min: None,
                per_day: None
            }
        ));
        assert!(matches!(
            read(r#"{"do":"calibrate","wet":true}"#),
            Action::Calibrate { wet: true }
        ));
        assert!(matches!(
            read(r#"{"do":"automatic","on":true}"#),
            Action::Automatic { on: true }
        ));
        for name in [
            "acknowledge",
            "water",
            "stop",
            "flowRun",
            "clearSettingsReset",
            "reformatLog",
        ] {
            read(&format!(r#"{{"do":"{name}"}}"#));
        }
    }
}
