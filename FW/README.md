# Canopy FW

ESP-IDF firmware for the M5Stack NanoC6. See [System/OVERVIEW.md](../System/OVERVIEW.md) for behaviour and the pin map.

## Prerequisites, build and flash
- **ESP-IDF v6.1.1**, exact version ([FW ADR-001](DECISIONS.md)). The build refuses other IDF lines.

### Install ESP-IDF (Linux, Ubuntu)
```sh
sudo apt-get install -y git wget flex bison gperf python3 python3-pip python3-venv \
    cmake ninja-build ccache libffi-dev libssl-dev dfu-util libusb-1.0-0
mkdir -p ~/esp && cd ~/esp
git clone -b v6.1.1 --recursive --depth 1 --shallow-submodules \
    https://github.com/espressif/esp-idf.git esp-idf-v6.1.1
cd esp-idf-v6.1.1 && ./install.sh esp32c6
```
The user must be in the `dialout` group to access the serial port.

In every new shell, activate the environment and check it:
```sh
. ~/esp/esp-idf-v6.1.1/export.sh
idf.py --version          # ESP-IDF v6.1.1
```

### Serial port
The NanoC6 enumerates as `303a:1001` "Espressif USB JTAG/serial debug unit" (`/dev/ttyACM*`). Use the stable by-id path so a different serial adapter is never flashed by mistake:
```sh
export CANOPY_PORT=/dev/serial/by-id/usb-Espressif_USB_JTAG_serial_debug_unit_9C:CC:01:33:C4:88-if00
esptool --port $CANOPY_PORT chip-id   # read-only sanity check: ESP32-C6FH4, 4 MB flash
```
The by-id name contains the board's MAC; adjust it for another board.

### Build, flash and monitor
```sh
cd FW
idf.py build
idf.py -p $CANOPY_PORT flash monitor     # Ctrl+] leaves the monitor
```
**Shortcut:** `FW/tools/idf <args>` runs `idf.py -p <C6 port> <args>` with ESP-IDF activated, from any shell and any folder (for example `FW/tools/idf flash monitor`). `CANOPY_PORT` overrides the port. In VS Code the same commands are tasks (Terminal > Run Task: *FW: build*, *FW: flash* (no monitor, so the port stays free), *FW: flash and monitor*, *FW: monitor*, *FW: core dump info*, *FW: regenerate sdkconfig*); Ctrl+Shift+B builds.

After `sdkconfig.defaults` changes (for example after a `git pull`), delete the generated `sdkconfig` before building: values already in `sdkconfig` win over the defaults.

`idf.py flash` writes the bootloader, partition table, `otadata` and the app to `ota_0`. It does not touch `nvs` or `log`. To wipe everything (settings, bonds, log): `idf.py -p $CANOPY_PORT erase-flash`.

The board resets into the bootloader through the USB Serial/JTAG port, so no button press is needed. If it ever stops responding, hold the button while powering it up (USB, or the barrel supply in the final wiring) to force download mode.

**The C6 gets 5 V from its red Grove wire or from USB, never both** (System ADR-009): its Grove 5 V is tied to the USB 5 V with no diode. For development, disconnect the C6's red Grove wire and use an ordinary USB cable; the Watering Unit still runs from the barrel supply through the splitter. Plug in USB before switching the barrel supply on, and switch it off before unplugging USB.

### Debug console
The monitor shows the log and a `canopy>` prompt. Commands:

| Command | Does |
|---------|------|
| `help` | List commands |
| `version` | Firmware, ESP-IDF and chip versions |
| `heap` | Free heap |
| `parts` | Flash partitions, marking the running app |
| `tasks` | Tasks with state, priority and the least free stack since boot; `<- low` under 512 bytes |
| `log_level <tag\|*> <level>` | Change a log level at runtime (none, error, warn, info, debug); resets on reboot. NimBLE is built at warning level, so it can't go lower |
| `coredump` / `coredump erase` | The stored core dump: size, crashed task, PC, cause, and whether it came from the running build; or erase it |
| `crash yes` | Crash on purpose to test the core dump |
| `led blue off\|on\|blink` | Blue LED: off, steady (connected) or 2 Hz blink (pairing window) |
| `led rgb <r> <g> <b>` / `led rgb off` | RGB LED fixed colour, 0-255 per channel, unscaled |
| `led moist <pct> [critical]` | RGB moisture gradient: green at 100 %, yellow at 80 %, red at or below critical (default 55) |
| `led sweep [critical]` | Runs the gradient (critical default 55) from 100 % down to 0 % in 5 % steps, 0.3 s each |
| `led fault` | RGB red blinking at 1 Hz |
| `led white` | RGB steady dim white, as shown while there is no valid % |
| `led auto` | Give the RGB LED back to the app task (moisture gradient, dim white, fault blink). Every other RGB command above keeps the LED until then |
| `ir nec <addr> <cmd>` | IR test frame in the NEC format (address and command 0-255, `0x..` accepted), 38 kHz carrier |
| `ir burst <ms>` | Continuous 38 kHz carrier for 1-1000 ms |
| `ir ac <mode> <temp> <fan> [swing] [power]` | Electra AC frame: mode `cool`, `heat`, `auto`, `dry`, `fan` or `off` (`off` is not on the remote and not yet tried on the AC), 16-30 °C, fan `low`, `med`, `high` or `auto`. `power` switches the AC over (off to on, on to off), as the remote's power button does |
| `ir code <hex>` | Electra AC frame from its 34-bit code, for example `ir code 0x070C80002` |
| `moisture` | One moisture reading: % once calibrated (or *not calibrated* / *out of range*), and calibrated mV (higher is drier): trimmed mean of 32 samples over about 320 ms, with their min and max |
| `moisture watch <s>` | One reading a second for 1-600 s |
| `moisture last` | The latest minute reading (what the RGB LED shows): % or why there is none, how long ago, and when the next is due |
| `pump` | Pump state: off, or on with elapsed and planned ms |
| `pump <seconds>` | Run the pump for 1-75 s; it stops by itself ([ADR-007](DECISIONS.md)). A raw debug command: it skips the watering logic (no daily count, no check, no log record) and the 500 ml limit |
| `pump stop` | Stop the pump now |
| `pump guard <s>` | Run 1-10 s with the stop timer cancelled, so the pump's guard has to stop it, 1-1.5 s late ([ADR-007](DECISIONS.md)) |
| `settings` | Every setting with its range and default, the watering run it gives, the calibration state and the *settings reset* flag ([ADR-008](DECISIONS.md), System ADR-010) |
| `settings ack` | Clear the *settings reset* flag (raised when NVS had to be erased at boot, or the settings were found missing: lost, or a new C6) |
| `set <key> <value>` | Change a setting, stored at once; refused with the reason if it breaks a range or a limit. `flow_dml` is in 0.1 ml/s; 0 unsets `amount_ml` and the calibration points |
| `calibrate dry\|wet` | Store the sensor's reading now as 0 % (dry) or 100 % (wet): 10 readings 1 s apart (about 10 s, a job in the app task), refused if they spread more than 20 mV, if the pump runs or starts, or if dry is not 100 mV above wet |
| `water` / `water stop` | Manual watering with the set amount (refused while the pump runs or with no amount set); stop any run now, manual or automatic (System ADR-011) |
| `water flow` | Flow calibration (System ADR-007): run the pump for 10 s; the ml measured is `flow_dml`. No daily count, no check, no log record |
| `water hourly` | Debug: take the hourly reading and the watering decision now (the hourly schedule from boot stays), to test automatic watering without waiting an hour |
| `ack` | Acknowledge the fault, like a short press |
| `status` | The latest reading and the next ones, the pump, the fault, the daily-limit warning, the check, the automatic runs in the last 24 hours, every reason automatic watering is not ready, and the last calibration result |
| `log` / `log <n>` | The newest 20 (or n) records of the flash log, decoded: sequence number, time (UTC, or seconds since boot when unsynced), type and data ([ADR-010](DECISIONS.md)) |
| `log from <seq> [n]` | n records (default 20) from a sequence number on |
| `log check` | Walk the whole log: holes in the sequence numbers (records lost: cut short by a power cut, or damaged), test records out of step, and a count by type |
| `log fill <n>` | Tests only: append n test records, to reach a wrap quickly (the log holds 16 320) |
| `log erase` | Tests only: erase the log; the sequence numbers go on from where they were |
| `log reinit` | Only while the log is unavailable (it could not be opened at boot): reformat it; it starts again from record 1, its old records lost. Refused otherwise |
| `log fail` | Tests only: make the log unavailable, as if it could not be opened; a reboot opens it again |
| `time` | The clock (UTC, to the millisecond) or *Not set*, the uptime, the last reset reason, and whether the clock was kept across it ([ADR-010](DECISIONS.md)) |
| `time set <unix>` | Set the clock to Unix seconds UTC (on Linux `date +%s`), as the Host will over BLE: the first set after a power cut writes a *time set* record, a move over 2 s a *time jump* record; a time before 2026 is refused |
| `ble` | The connections, the pairing window, and the bonds, the most recently connected first |
| `ble pair` | Open the pairing window (until a device pairs, 1 minute at most), as a triple press does |
| `ble changed` | Tell every bonded device, now or when it next connects, to look at the characteristics again; for one that kept an old layout |
| `ble clear yes` | Drop every connection and delete every bond; each device must forget the C6 on its side (`canopy-cli unpair`, on Linux `bluetoothctl remove`), then pair again (System ADR-013) |
| `restart` | Reboot |

Button: a short press acknowledges the fault, a 2 s hold starts manual watering, and any press while the pump runs stops it at once (System ADR-011). A triple press opens the pairing window until a device pairs, 1 minute at most. The watering cycle logs under the tag `watering`, the readings under `app`.

After a crash the C6 stores a core dump and reboots; `coredump` on the console confirms it. To decode it, leave the monitor and run `idf.py -p $CANOPY_PORT coredump-info` with the same build (it needs the matching `build/canopy.elf`).

## PC unit tests
The pure-logic modules (button gestures, LED gradient, IR codec, moisture filter and calibration, settings rules, the watering cycle, the log record and ring buffer on a simulated NOR flash, the clock's time-set rule and anchor, the BLE messages and the bond list) are tested on the PC with Unity from the ESP-IDF tree ([ADR-005](DECISIONS.md)). Needs only `cmake`, `ninja` and `gcc`; ESP-IDF does not have to be activated.
```sh
FW/test/host/run      # builds with -Werror and sanitizers, runs ctest
```
In VS Code: Terminal > Run Task > *FW: PC tests*.

**CI:** on every PR that touches `FW/`, and on pushes to `main`, GitHub Actions runs these tests and builds the firmware inside Espressif's `espressif/idf:v6.1.1` image (`.github/workflows/fw.yml`).

## Layout
| Path | Contents |
|------|----------|
| `main/` | `app_main`, debug console (`app_console.c`, commands in `cmd_<area>.c`, [ADR-005](DECISIONS.md)); `app.c` is the app task ([ADR-009](DECISIONS.md)): readings every minute and every hour (never while the pump runs, nor in the 2 s after), the watering cycle, the RGB LED (gradient, dim white with no valid %, fault blink) and the calibration job |
| `components/button/` | Button on GPIO9: 10 ms polling task; `gesture.c` is the pure-logic gesture detector ([ADR-004](DECISIONS.md)) |
| `components/leds/` | RGB LED (WS2812 via `espressif/led_strip`) and blue LED, with blink modes; `led_color.c` is the pure-logic moisture gradient |
| `components/ir/` | IR LED on GPIO3 through RMT with a 38 kHz carrier; `ir_codec.c` is the pure-logic frame building (NEC test frame, timings to RMT symbols) and `ir_electra.c` the Electra AC frames |
| `components/moisture/` | Moisture sensor on GPIO1 (ADC1 channel 1, 12 dB, eFuse calibration) in mV ([ADR-006](DECISIONS.md)); `mv_filter.c` (trimmed mean) and `moisture_cal.c` (calibration points, mV to %) are pure logic |
| `components/pump/` | Pump on GPIO2 with a hard 75 s cap (`pump_limits.h`), a timer stop and a watchdog-watched guard task ([ADR-007](DECISIONS.md)) |
| `components/settings/` | Settings ([ADR-008](DECISIONS.md), System ADR-010); `settings_rules.c` is the pure-logic table of ranges and defaults, the refusal checks and the ml-to-run-time conversion |
| `components/watering/` | The automatic watering cycle (System ADR-011, [ADR-009](DECISIONS.md)): `watering.c` is the pure-logic state machine (hourly decision, soak and check, fault, daily-limit warning, rolling 24 h limit, manual runs, what survives a reboot); the app task wires it up in task 3.6 |
| `components/clock/` | The clock (System ADR-012, [ADR-010](DECISIONS.md)): kept across every reset but a power cut by an anchor in RTC memory; `clock_rule.c` (the time-set rule and the anchor's check) is pure and PC-tested |
| `components/flashlog/` | The flash log on the `log` partition (System ADR-012, [ADR-010](DECISIONS.md)): `flashlog_record.c` (the 16-byte record and its CRC) and `flashlog_ring.c` (the ring buffer over 64 sectors with a header each) are pure and PC-tested; `flashlog.c` is the partition access with a mutex, so any task may append |
| `components/ble/` | NimBLE ([PROTOCOL.md](../System/PROTOCOL.md), System ADR-013): advertising, the pairing window, bonds, dropping unknown devices, the GATT service and its notifications; `ble_status.c`, `ble_command.c` and `ble_log.c` (the messages), `ble_codes.h` (the result codes) and `bond_list.c` (which bond to drop) are pure logic. `main/ble_app.c` fills Status and Settings, carries out the commands ([ADR-012](DECISIONS.md)) and drives the blue LED; `main/log_transfer.c` sends the log ([ADR-013](DECISIONS.md)) |
| `partitions.csv` | Flash layout ([ADR-003](DECISIONS.md)) |
| `sdkconfig.defaults` | Build configuration; `sdkconfig` is generated and not committed ([ADR-002](DECISIONS.md)) |
| `dependencies.lock` | Exact component versions, committed |
| `test/host/` | PC unit tests ([ADR-005](DECISIONS.md)) |
| `tools/idf` | `idf.py` wrapper used by the VS Code tasks in `.vscode/tasks.json` |

