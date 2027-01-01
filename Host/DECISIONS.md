# Canopy Host: Architecture Decisions

Host-specific ADRs. System-wide decisions are in [System/DECISIONS.md](../System/DECISIONS.md). Use the template there.

---

## ADR-001: Toolchain and dependency versions

**Date**: 2026-12-19
**Status**: Accepted

**Context**: System ADR-002 chose Tauri 2 + Rust with `btleplug`. Builds must be reproducible on the Linux dev machine and on Windows.

**Decision**:

| Item | Version | Pinned by |
|------|---------|-----------|
| Rust | **1.100.1** (stable, 2026-11-25), edition 2024 | `Host/rust-toolchain.toml` |
| `tauri` / `tauri-build` | **2.13.1** / 2.8.1 | `Host/Cargo.toml` + `Cargo.lock` |
| `tauri-cli` | **2.13.1** (same minor as `tauri`) | `cargo install tauri-cli --version 2.13.1 --locked`, when first needed |
| `btleplug` | **0.13.6** | `Host/Cargo.toml` + `Cargo.lock` |
| Node.js | **22.22.1** | `Host/ui/.node-version` (added 2026-12-30, ADR-004) |
| Svelte / Vite / TypeScript | **5.64.0** / 8.4.6 / 6.0.3 | `Host/ui/package.json` + `package-lock.json`. TypeScript stays on 6 while `svelte-check` supports 7 only experimentally |
| Plugins (Phase 7) | notification 2.8.1, autostart 2.7.0, single-instance 2.5.5; `windows-registry` 0.6.1 (ADR-007) | `Host/Cargo.toml` + `Cargo.lock` |

`Cargo.lock` is committed. Versions change only deliberately, updating this table.

**Reasoning**: The latest stable releases on 2026-12-19. Tauri 2.13 needs Rust ≥1.92, so 1.100.1 covers it. `btleplug` 0.13.x is the maintained line (0.13.6 released 2026-12-14). An exact toolchain plus a committed lock file give identical builds on both machines.

**Alternatives considered**:
- **Floating `stable` toolchain**: rejected. A Rust update could change builds without a commit.
- **`btleplug` from git `master`**: rejected. Not reproducible; only if a needed fix (for example Windows pairing, Host 5.3) is unreleased.

**Consequences**: The frontend started as plain static HTML; since Phase 7 it is built with npm (ADR-004).

---

## ADR-002: Windows builds on GitHub Actions

**Date**: 2026-12-19
**Status**: Accepted

**Context**: Development happens on Linux, but `Canopy.exe` and `canopy-cli.exe` run on Windows 11. Tauri cannot be cross-compiled reliably.

**Decision**: The workflow `.github/workflows/host-windows.yml` builds both on a GitHub-hosted `windows-2025` runner. It runs the tests (except the app crate), builds release binaries with `--features canopy-app/custom-protocol`, and uploads them as a run artifact kept for 30 days. Triggers: pull requests and pushes to `main` that touch `Host/` (Markdown files excluded), tags `host-v*`, and manual runs. Third-party actions are pinned to commit SHAs.

**Reasoning**: Nothing to install on the Windows PC. Every exe comes from a known commit, built with the pinned toolchain (Host ADR-001). A PR shows whether the Windows build still works before merging.

**Alternatives considered**:
- **Build on the Windows PC** (Rust + Visual Studio Build Tools): not chosen. A full toolchain on that machine, and builds not tied to commits. It stays the fallback if Actions is unavailable.
- **Cross-compile from Linux (`cargo-xwin`)**: rejected. Experimental for Tauri, and it needs Microsoft SDK files under their licence.

**Consequences**:
- Builds use the private repo's free Actions minutes (2,000 a month on GitHub Free; Windows runners reportedly count double). Builds run only when `Host/` changes, not on every push.
- GitHub Free accounts without a payment method have sometimes reported "Usage blocked". If that happens: make the repo public or fall back to building on the Windows PC.
- Plain `cargo build` gives a dev build of the app. Release builds need `--features canopy-app/custom-protocol` (or the Tauri CLI).
- Tray behaviour still has to be checked by hand on Windows (CLAUDE.md).

---

## ADR-003: Our own pairing code beside btleplug

**Date**: 2026-12-28
**Status**: Accepted (Host task 5.3; tested on Windows 11)

**Context**: `btleplug` 0.13.6 scans, connects, reads and writes, but has no pairing on any system.

**Decision**: `canopy-ble/src/pairing.rs` pairs through BlueZ (`bluez-async`) on Linux and WinRT custom pairing (`windows`) on Windows. Both crates are the versions `btleplug` already uses. `btleplug` does everything else, except the search on Linux, which asks BlueZ for an LE-only scan: `btleplug`'s takes turns with a Classic Bluetooth scan, and finding the C6 took 10-17 s at times. Opening a connection is tried up to 3 times, as it sometimes fails just after a scan.

**Alternatives considered**:
- **Pair in the system's Bluetooth settings**: rejected as the only way. The app could not guide the user through it. It stays possible.
- **WinRT directly for everything**: rejected for now. It would not run on Linux, where development happens.

**Consequences**: The Windows code compiles from Linux (`cargo check --target x86_64-pc-windows-msvc`) but runs only on Windows. When the C6 refuses to pair, Windows reports only status 19 (failed), so the Host can't tell a closed window from another failure and asks the user to check the blue LED.

---

## ADR-004: Window contents in Svelte and TypeScript

**Date**: 2026-12-30
**Status**: Accepted (Phase 7 brainstorm, Semion's call)

**Context**: Tauri shows its windows as web pages (System ADR-002). Host ADR-001 left open how those pages are written. The app needs a popup, settings, calibration steps and a log viewer with a chart, all showing values that change while they are open.

**Decision**: Svelte 5 with TypeScript, built by Vite. The Rust side does all Bluetooth, log and settings work and sends the pages a ready state; the pages only show it and send commands back. npm packages are pinned by a committed `package-lock.json`, installed with `npm ci`.

**Reasoning**: Svelte suits values that keep changing and compiles to little plain JavaScript, so the result is still a single `Canopy.exe`. TypeScript catches a wrong field name when building.

**Alternatives considered**:
- **Plain HTML and JavaScript**: rejected. No build step, but more code by hand for the live values and forms, with fewer mistakes caught early.
- **React**: rejected. Heavier, with more code for the same screens.

**Consequences**: Building the app needs Node.js here and in the Windows workflow. `canopy-cli` does not.

---

## ADR-005: A popup by the tray, and one larger window

**Date**: 2026-12-30
**Status**: Accepted (Phase 7 brainstorm, Semion's calls, chosen from mockups)

**Context**: The app is used for a few seconds at a time: a look at the soil, a watering, an AC change. Settings, calibration and the log are used rarely.

**Decision**:
- **Popup:** a left click on the tray icon opens a small borderless window beside it with the daily controls: moisture, fault, watering, the automatic watering switch and the AC. A click elsewhere or Esc closes it.
- **Window:** the log, settings and calibration are tabs of an ordinary window, opened from the popup or the tray menu.
- **Starting Canopy by hand** opens the popup, also when it already runs: Windows keeps new tray icons out of sight, so otherwise nothing would seem to happen (added in task 7.2). Opened that way it stays until the user has clicked or typed in it, as on Windows it can lose the focus by itself after a start (task 7.7); the tray icon and Esc close it at any time.
- **Theme:** both follow the Windows light or dark setting.
- **Disconnected:** the last known values stay, greyed out and with their time; the controls are disabled.
- **Autostart:** asked on the first run, with a switch in Settings. The exe is portable, so the stored path is corrected if it has moved.

**Reasoning**: The popup puts daily use one click away. The larger window gives the chart and the settings the room they need.

**Alternatives considered**:
- **One window with a Home page and tabs**: simpler, one window to test, but a daily action takes longer.
- **One window with a side menu**: rejected. Plant and AC would be on separate pages.
- **Autostart on or off without asking**: rejected. On would act on a PC where the exe was only tried; off would miss faults after a restart.

**Consequences**: The popup's position (taskbar side, display scaling, several screens) and its closing have to be checked on Windows. Its contents are first built in an ordinary window, which also runs on Linux.

---

## ADR-006: The tray icon: a tree drawn in code

**Date**: 2027-01-01
**Status**: Accepted (task 7.1; the shape, the fault and the no-reading looks are Semion's calls, chosen from mockups)

**Context**: The icon shows the state of the plant at a glance, at 16 px on a light or dark taskbar. Windows asks for 16, 20, 24 or 32 px depending on the display scaling.

**Decision**:
- **Shape:** a tree with a three-lobed crown. It is also the app's own icon.
- **Moisture:** the crown goes from green (100 %) to yellow (critical) in 8 steps. Only a reading at or below critical gets the last one.
- **Fault:** the whole crown turns red with a white "!".
- **Disconnected:** all grey.
- **No valid %** (not calibrated, or the sensor out of range): connected, but only the crown's outline is drawn.
- **Drawn in code** (`src-tauri/src/icon.rs`) at the size asked for, with the trunk and the "!" on whole pixels. The files in `icons/` are written from the same code.

**Reasoning**: The three lobes still read as a tree at 16 px and leave a large area for the colour. A "!" across the crown is readable at 16 px; in a corner badge it blurs. The outline cannot be mistaken for healthy soil or for a lost connection. Drawing 11 states at 4 sizes takes about a hundred lines and no image files.

**Alternatives considered**:
- **Round crown**: looks like a sign or a pin when small. **Wide canopy**: less colour, and its forked trunk blurs. **Crown with a water drop**: the drop is lost at 16 px.
- **A red "!" badge over the coloured tree**: keeps the moisture colour, but is hard to read when small.
- **Grey or green without a valid %**: grey hides whether the C6 is connected; green suggests wet soil.
- **44 image files**: rejected, all to be redone for every change of colour or shape.

---

## ADR-007: Notifications and starting with Windows

**Date**: 2027-01-01
**Status**: Accepted (task 7.7)

**Context**: The app notifies on a fault and on the daily-limit warning, also when it finds one on connecting (System ADR-011), and can start with Windows (ADR-005). `Canopy.exe` is portable, and Windows drops notifications from a program that no installer has made known.

**Decision**:
- **Known to Windows:** at every start the app enters its name and icon under `HKCU\Software\Classes\AppUserModelId\io.github.semi10.canopy`, for this user only and without admin rights. The icon is a file beside the log copy.
- **Once per problem:** a notification comes when a flag goes up, not with every Status. A short loss of the connection does not repeat it. After more than an hour without the C6, or a restart of the app, a problem still there counts as new.
- **A click on the notification** opens the popup, where the fault is confirmed.
- **Starting with Windows:** the `autostart` plugin's entry in the user's `Run` key, with `--autostart`, which keeps the popup closed. The popup asks once, on the first run, also while it is still looking for the C6 (but not during the pairing); the answer is in `settings.json` beside the log copy. At every start an entry that is on is written again with the exe's present path. One switched off in the Task Manager counts as off and is left alone.
- **`Canopy.exe --test-toast`** shows a test notification, also from the running app.

**Reasoning**: A fault can be confirmed with the C6's button while the PC sleeps and come back before it wakes, which looks the same as one that never went away; the hour covers that, and repeats an unsolved problem once each morning. A real fault needs a failed watering, so without the test option nobody would know whether Windows shows the notifications until one is needed.

**Alternatives considered**:
- **Borrow PowerShell's identity** (the usual shortcut for portable programs): rejected, the notifications would carry its name.
- **An installer, or a Start menu shortcut with the identity**: rejected, the app is portable and a shortcut breaks when the exe moves.
- **Notify on every reconnect**: rejected, a weak connection would repeat the same problem all day.

**Consequences**: Deleting the exe leaves two small registry entries and the data folder behind; the switch in Settings removes the autostart one. A click on a notification that has already moved to the notification centre may do nothing.

---

## ADR-008: A diary file, and a log copy that cannot stop the app

**Date**: 2027-01-01
**Status**: Accepted (Phase 7 review; the diary is Semion's call)

**Context**: The app runs all day out of sight. When something odd happened (the popup that closed by itself, task 7.7), nothing was left to look at. The review also found that a damaged copy of the log kept the whole app from working.

**Decision**:
- **Diary:** `diary.txt` beside the log copy gets a line, with the time in UTC, for each start and quit, connection and loss with its reason, icon change, notification, opening and closing of the popup with its reason, refused action and crash. At 500 KB it becomes `diary.old.txt`, in place of the one before. It is never sent anywhere.
- **Damaged log copy:** the app puts it aside as `log.<n>.bin` and fetches the log from the C6 again. `canopy-cli`, where the user names the file, still refuses one that is not a log.
- **If the connection task ends by itself,** the icon and the popup show "not connected" and ask for a restart of the app, instead of leaving the last values as if they were true.

**Reasoning**: The copy is mostly a cache of what the C6 holds (about 2 years), so starting it again costs one long fetch, while a fault nobody is told about can cost the plant. A text file needs no tool to read on the PC.

**Alternatives considered**:
- **The Windows event log**: rejected, harder to find and to pass on.
- **A logging library**: not needed for a few lines an hour.
