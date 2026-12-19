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

_Build, flash and monitor steps are written in Phase 0 (tasks 0.3 and 0.4)._

Note: hold the C6 button while plugging in USB to force download mode.
