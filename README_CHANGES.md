# Changes in vscpl2drv-btdetect

Every change that goes into a release is listed here, newest release first.
Add each change under **Unreleased** when it is made. When a release is
tagged, rename **Unreleased** to the version and date, and start a new
**Unreleased** section above it.

## Unreleased

- Docs: link to the documentation at the top of the README
- vscp library b77097bc: VSCP event dates read from JSON and XML were one month late, and the legacy JSON key `vscpObId` is read
- Docs: install with apt from the VSCP apt repository, https://apt.vscp.org
- Manual: new page Good to know (adapters without LE, Bluetooth access, random addresses, advertising intervals, why the driver has its own scanners, what is tested), with links from the other pages

## v26.12.2 - 2026-12-17

The driver is rewritten for Bluetooth LE. The old Windows-only driver for classic Bluetooth (wxWidgets) is gone.

- Scans for Bluetooth LE advertisements on Linux (BlueZ over D-Bus), Windows (WinRT advertisement watcher) and macOS (CoreBluetooth), with only what each system has
- Watches devices by address or advertised name (* and ?), each with index, zone, subzone, timeout, RSSI limit and GUID from address; report-all for every device
- Configurable events when a device comes and when it leaves, with data tokens ({{zone}}, {{rssi}}, {{address[0]}}, {{name}}, ...). The default is CLASS1.INFORMATION Token activity (token type 18, Bluetooth) and Detect
- Registers with the presence, RSSI and last-heard time of each device; Level II and Level I register access; an MDF
- Linux: discovery is restarted every cycle so devices with a steady signal are heard again; service and manufacturer data count as advertisements (BTHome sensors); adapters without LE are reported
- JSON configuration, CMake build, packages for Linux, Raspberry Pi (bookworm and trixie, 32- and 64-bit), macOS and Windows; the manual on GitHub Pages and as a PDF
- The vscp submodule is replaced by FetchContent of a fixed vscp commit
- Windows: the WinRT scanner is compiled as C++20 (C++/WinRT coroutines)
