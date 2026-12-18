# vscpl2drv-btdetect

* **Available for**: Linux (also Raspberry Pi, 32- and 64-bit), Windows, macOS
* **Driver Linux**: libvscpl2drv-btdetect.so
* **Driver Windows**: vscpl2drv-btdetect.dll
* **Driver macOS**: libvscpl2drv-btdetect.dylib

vscpl2drv-btdetect is a VSCP Level II driver that tells when Bluetooth LE devices come near and when they leave. The [VSCP daemon](https://github.com/grodansparadis/vscp-tcpip-daemon) (vscpd) and the [VSCP MQTT daemon](https://github.com/grodansparadis/vscp-mqtt-daemon) (mqttvscpd) can both load it.

Bluetooth LE devices send short radio messages, *advertisements*, every few hundred milliseconds to every few seconds: key tags, beacons, smart watches, fitness bands, sensors, buttons. The driver listens for them:

* **A device comes** when the driver hears it. The driver sends the device's *detect* events.
* **A device leaves** when the driver has not heard it for its `timeout` (60 seconds by default). The driver sends its *leave* events.

So the driver can tell that someone came home (the key tag on their key ring), that a car is in the garage (a beacon in the car), or that a person is in a room.

The events are set in the configuration, per device or for all. The default events are those VSCP has for token devices, such as RFID cards: [CLASS1.INFORMATION, Token activity](./events.md) with the Bluetooth address, and *Detect*. Other events, with their data built from tokens such as `{{zone}}`, `{{rssi}}` and `{{address[2]}}`, can be used instead.

The driver also has [registers](./registers.md) that tell which devices are present, how strong their signal was and when they were last heard.

It scans with what each system has:

* **Linux** (also Raspberry Pi): BlueZ, the Linux Bluetooth service, over D-Bus;
* **Windows** 10 and 11: the Bluetooth LE advertisement watcher of Windows;
* **macOS**: CoreBluetooth.

The driver replaces the old Windows-only vscpl2drv-btdetect for classic Bluetooth.

Before you start, read [Good to know](./notes.md): the adapter must have Bluetooth LE, the daemon needs Bluetooth access, phones change their address, and some devices advertise seldom.

* The source is [on GitHub](https://github.com/grodansparadis/vscpl2drv-btdetect).
* The manual is [here](https://grodansparadis.github.io/vscpl2drv-btdetect), and as [a PDF](https://github.com/grodansparadis/vscpl2drv-btdetect/releases/download/docs-latest/vscpl2drv-btdetect.pdf).
* The module description file (MDF) is [mdf/vscpl2drv-btdetect.json](https://github.com/grodansparadis/vscpl2drv-btdetect/blob/master/mdf/vscpl2drv-btdetect.json).
* The Level II driver interface is described in [the VSCP specification](https://grodansparadis.github.io/vscp-doc-spec/#/./vscp_driver_interfaces).

[filename](./bottom-copyright.md ':include')
