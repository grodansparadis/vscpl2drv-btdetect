# vscpl2drv-btdetect

[![License: MIT](https://img.shields.io/badge/license-MIT-blue.svg)](LICENSE)
[![Linux](https://github.com/grodansparadis/vscpl2drv-btdetect/actions/workflows/build-linux.yml/badge.svg?branch=master)](https://github.com/grodansparadis/vscpl2drv-btdetect/actions/workflows/build-linux.yml?query=branch%3Amaster)
[![Windows](https://github.com/grodansparadis/vscpl2drv-btdetect/actions/workflows/build-windows.yml/badge.svg?branch=master)](https://github.com/grodansparadis/vscpl2drv-btdetect/actions/workflows/build-windows.yml?query=branch%3Amaster)
[![macOS](https://github.com/grodansparadis/vscpl2drv-btdetect/actions/workflows/build-macos.yml/badge.svg?branch=master)](https://github.com/grodansparadis/vscpl2drv-btdetect/actions/workflows/build-macos.yml?query=branch%3Amaster)
[![Raspberry Pi 64-bit](https://github.com/grodansparadis/vscpl2drv-btdetect/actions/workflows/build-raspberry-pi-arm64.yml/badge.svg?branch=master)](https://github.com/grodansparadis/vscpl2drv-btdetect/actions/workflows/build-raspberry-pi-arm64.yml?query=branch%3Amaster)
[![Raspberry Pi 32-bit](https://github.com/grodansparadis/vscpl2drv-btdetect/actions/workflows/build-raspberry-pi-armhf.yml/badge.svg?branch=master)](https://github.com/grodansparadis/vscpl2drv-btdetect/actions/workflows/build-raspberry-pi-armhf.yml?query=branch%3Amaster)
[![PDF manual](https://github.com/grodansparadis/vscpl2drv-btdetect/actions/workflows/docs-pdf.yml/badge.svg?branch=master)](https://github.com/grodansparadis/vscpl2drv-btdetect/actions/workflows/docs-pdf.yml?query=branch%3Amaster)

<img src="./logo.png" width="100">

**Documentation:** <https://grodansparadis.github.io/vscpl2drv-btdetect/>

* **Available for**: Linux (also Raspberry Pi, 32- and 64-bit), Windows, macOS
* **Driver Linux**: libvscpl2drv-btdetect.so
* **Driver Windows**: vscpl2drv-btdetect.dll
* **Driver macOS**: libvscpl2drv-btdetect.dylib

A VSCP Level II driver that sends events when Bluetooth LE devices come near and when they leave: key tags, beacons, watches, sensors, buttons. The [VSCP daemon](https://github.com/grodansparadis/vscp-tcpip-daemon) and the [VSCP MQTT daemon](https://github.com/grodansparadis/vscp-mqtt-daemon) can load it.

* Devices are watched by their Bluetooth address or their advertised name (with `*` and `?`), each with its zone, subzone, index, timeout and RSSI limit.
* When a device is heard it *comes*; when it has not been heard for its timeout it *leaves*.
* The default events are CLASS1.INFORMATION *Token activity* (token type 18, Bluetooth device, with the address) and *Detect*. Every device can have its own events, with data from tokens such as `{{zone}}`, `{{rssi}}`, `{{address[2]}}` and `{{name}}`.
* Registers tell which devices are present, their RSSI and when they were last heard.
* It scans with what each system has: BlueZ over D-Bus on Linux, the WinRT advertisement watcher on Windows, CoreBluetooth on macOS.

The driver replaces the old Windows-only vscpl2drv-btdetect for classic Bluetooth.

## Documentation

Read [Good to know](https://grodansparadis.github.io/vscpl2drv-btdetect/#/notes) first: the adapter must have Bluetooth LE, the daemon needs Bluetooth access, phones change their address, and some devices advertise seldom.

* **The manual:** <https://grodansparadis.github.io/vscpl2drv-btdetect>
* **As a PDF:** [vscpl2drv-btdetect.pdf](https://github.com/grodansparadis/vscpl2drv-btdetect/releases/download/docs-latest/vscpl2drv-btdetect.pdf). Every release also has the PDF of its own version.
* **Man page:** `man vscpl2drv-btdetect`
* **MDF:** [mdf/vscpl2drv-btdetect.json](mdf/vscpl2drv-btdetect.json)

## Install

[Releases](https://github.com/grodansparadis/vscpl2drv-btdetect/releases) have packages for Linux (deb, rpm, tar.gz), Raspberry Pi (arm64 and armhf deb, for Raspberry Pi OS bookworm and trixie), macOS and Windows, with SHA256 checksums. On Linux the daemon's user must be in the group `bluetooth`. See [Install the driver](https://grodansparadis.github.io/vscpl2drv-btdetect/#/install).

## Build

The VSCP sources are fetched with CMake's FetchContent, at the commit named in `cmake/vscp-sources.cmake`.

**Linux** (also on a Raspberry Pi):

```bash
sudo apt install build-essential cmake pandoc libsystemd-dev libssl-dev libexpat1-dev
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
ctest --test-dir build --output-on-failure
```

macOS, Windows and cross-compiling for the Raspberry Pi are described in [Build the driver from source](https://grodansparadis.github.io/vscpl2drv-btdetect/#/build).

## Configure

```json
{
  "devices": [
    { "label": "Keys", "address": "D4:3A:2C:01:02:03", "zone": 1, "subzone": 1, "timeout": 60 }
  ]
}
```

See [Configure the driver](https://grodansparadis.github.io/vscpl2drv-btdetect/#/configure).

## License

MIT, see [LICENSE](LICENSE). Copyright (C) 2000-2026 Ake Hedman, the VSCP project.
