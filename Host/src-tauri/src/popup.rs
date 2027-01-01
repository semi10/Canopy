//! The popup by the tray icon: where it opens, and when it closes (Host ADR-005).

use std::sync::{Mutex, MutexGuard};
use std::time::{Duration, Instant};

use tauri::{
    AppHandle, Manager, PhysicalPosition, PhysicalRect, PhysicalSize, Rect, WebviewWindow,
};

/// The window's label in `tauri.conf.json`.
pub const LABEL: &str = "main";

/// Both in pixels before the display scaling.
const WIDTH: f64 = 380.0;
const MARGIN: f64 = 12.0;

/// Pressing the tray icon takes the focus from the popup, which closes it. A press this
/// soon after means "close", not "open again".
const SAME_PRESS: Duration = Duration::from_millis(300);

/// For this long after Canopy was started, the popup stays although it loses the focus:
/// the page takes the focus while it loads, and Explorer may take it back (seen on Windows 11).
const SETTLING: Duration = Duration::from_secs(5);

pub struct Popup(Mutex<Inner>);

struct Inner {
    /// Of its contents, before the display scaling.
    height: f64,
    /// The middle of the tray icon when it was last clicked.
    icon: Option<PhysicalPosition<f64>>,
    closed: Option<Instant>,
    /// When starting Canopy opened it.
    started: Option<Instant>,
    /// The press under way began with the popup open.
    closing: bool,
}

impl Default for Popup {
    fn default() -> Self {
        Self(Mutex::new(Inner {
            height: 480.0,
            icon: None,
            closed: None,
            started: None,
            closing: false,
        }))
    }
}

/// Keep it only briefly: calls to a window wait for the main thread, which may want it too.
fn inner(app: &AppHandle) -> MutexGuard<'_, Inner> {
    let popup = app.state::<Popup>().inner();
    popup.0.lock().unwrap_or_else(|e| e.into_inner())
}

fn window(app: &AppHandle) -> Option<WebviewWindow> {
    app.get_webview_window(LABEL)
}

fn is_open(app: &AppHandle) -> bool {
    window(app).is_some_and(|w| w.is_visible().unwrap_or(false))
}

pub fn icon_pressed(app: &AppHandle) {
    let open = is_open(app);
    let mut inner = inner(app);
    inner.closing = open || inner.closed.is_some_and(|t| t.elapsed() < SAME_PRESS);
}

pub fn icon_released(app: &AppHandle, icon: Rect) {
    let corner = icon.position.to_physical::<f64>(1.0);
    let size = icon.size.to_physical::<f64>(1.0);
    let closing = {
        let mut inner = inner(app);
        inner.icon = Some(PhysicalPosition::new(
            corner.x + size.width / 2.0,
            corner.y + size.height / 2.0,
        ));
        std::mem::take(&mut inner.closing)
    };
    if closing { close(app) } else { open(app) }
}

/// Open it by the tray icon, or in the usual corner while the icon was not clicked yet.
pub fn open(app: &AppHandle) {
    if let Some(window) = window(app) {
        // Nothing can be done about a failure here; the next click tries again.
        let _ = place(app, &window)
            .and_then(|()| window.show())
            .and_then(|()| window.set_focus());
    }
}

/// Open it because Canopy was started, or started again.
pub fn open_at_start(app: &AppHandle) {
    inner(app).started = Some(Instant::now());
    open(app);
}

/// It lost the focus. If it stays, the tray icon, Esc or the next loss closes it.
pub fn left(app: &AppHandle) {
    let started = inner(app).started;
    if !settling(started, Instant::now()) {
        close(app);
    }
}

fn settling(started: Option<Instant>, now: Instant) -> bool {
    started.is_some_and(|at| now.duration_since(at) < SETTLING)
}

pub fn close(app: &AppHandle) {
    if let Some(window) = window(app) {
        let _ = window.hide();
    }
    let mut inner = inner(app);
    inner.closed = Some(Instant::now());
    inner.started = None;
}

/// Its contents are now this high.
pub fn fit(app: &AppHandle, height: f64) {
    inner(app).height = height;
    if let Some(window) = window(app).filter(|_| is_open(app)) {
        let _ = place(app, &window);
    }
}

fn place(app: &AppHandle, window: &WebviewWindow) -> tauri::Result<()> {
    let (height, icon) = {
        let inner = inner(app);
        (inner.height, inner.icon)
    };
    let holds = |area: PhysicalRect<i32, u32>, p: PhysicalPosition<f64>| {
        let (x, y) = (
            p.x - f64::from(area.position.x),
            p.y - f64::from(area.position.y),
        );
        (0.0..f64::from(area.size.width)).contains(&x)
            && (0.0..f64::from(area.size.height)).contains(&y)
    };
    let monitors = app.available_monitors()?;
    let monitor = icon.and_then(|icon| {
        monitors.into_iter().find(|m| {
            let whole = PhysicalRect {
                position: *m.position(),
                size: *m.size(),
            };
            holds(whole, icon)
        })
    });
    let Some(monitor) = monitor.map_or_else(|| app.primary_monitor(), |m| Ok(Some(m)))? else {
        return Ok(());
    };
    let (size, position) = beside(icon, height, monitor.scale_factor(), *monitor.work_area());
    window.set_size(size)?;
    window.set_position(position)
}

/// The popup's size and place: centred on the icon and against the taskbar's side of the
/// work area (the screen without the taskbar), but always inside it.
fn beside(
    icon: Option<PhysicalPosition<f64>>,
    height: f64,
    scale: f64,
    area: PhysicalRect<i32, u32>,
) -> (PhysicalSize<u32>, PhysicalPosition<i32>) {
    let margin = (MARGIN * scale).round() as i32;
    let (left, top) = (area.position.x, area.position.y);
    let (right, bottom) = (left + area.size.width as i32, top + area.size.height as i32);
    let width = (WIDTH * scale).ceil() as i32;
    let height = ((height * scale).ceil() as i32).min(bottom - top - 2 * margin);

    let last_x = right - margin - width;
    let x = icon.map_or(last_x, |i| i.x as i32 - width / 2);
    let at_top = icon.is_some_and(|i| i.y < f64::from(top + bottom) / 2.0);
    let y = if at_top {
        top + margin
    } else {
        bottom - margin - height
    };
    (
        PhysicalSize::new(width.max(1) as u32, height.max(1) as u32),
        PhysicalPosition::new(x.min(last_x).max(left + margin), y),
    )
}

#[cfg(test)]
mod tests {
    use super::*;

    fn area(x: i32, y: i32, width: u32, height: u32) -> PhysicalRect<i32, u32> {
        PhysicalRect {
            position: PhysicalPosition::new(x, y),
            size: PhysicalSize::new(width, height),
        }
    }

    fn at(
        icon: Option<(f64, f64)>,
        height: f64,
        scale: f64,
        area: PhysicalRect<i32, u32>,
    ) -> ((u32, u32), (i32, i32)) {
        let icon = icon.map(|(x, y)| PhysicalPosition::new(x, y));
        let (size, place) = beside(icon, height, scale, area);
        ((size.width, size.height), (place.x, place.y))
    }

    #[test]
    fn it_stays_while_canopy_starts() {
        let start = Instant::now();
        let after = |ms| start + Duration::from_millis(ms);
        assert!(settling(Some(start), after(0)));
        assert!(settling(Some(start), after(4_900)));
        assert!(!settling(Some(start), after(5_000)));
        // Opened with the icon or the menu.
        assert!(!settling(None, start));
    }

    #[test]
    fn it_opens_by_the_icon_and_inside_the_screen() {
        // Full HD with the taskbar below: 48 px of it at 100 %, 72 at 150 %.
        let screen = area(0, 0, 1920, 1032);
        assert_eq!(
            at(Some((1500.0, 1056.0)), 400.0, 1.0, screen),
            ((380, 400), (1310, 620))
        );
        assert_eq!(
            at(Some((1800.0, 1056.0)), 400.0, 1.0, screen),
            ((380, 400), (1528, 620))
        );
        assert_eq!(at(None, 400.0, 1.0, screen), ((380, 400), (1528, 620)));
        let scaled = area(0, 0, 1920, 1008);
        assert_eq!(
            at(Some((1800.0, 1044.0)), 400.0, 1.5, scaled),
            ((570, 600), (1332, 390))
        );
        // The taskbar above, and a screen left of the main one.
        let above = area(-1920, 48, 1920, 1032);
        assert_eq!(
            at(Some((-300.0, 24.0)), 400.0, 1.0, above),
            ((380, 400), (-490, 60))
        );
        // Contents higher than the screen: the page scrolls.
        assert_eq!(at(None, 3000.0, 1.0, screen), ((380, 1008), (1528, 12)));
    }
}
