% VSCPL2DRV-BTDETECT(1) VSCP Level II driver
% Åke Hedman, the VSCP project
% December 2026

# NAME

vscpl2drv-btdetect - VSCP events when Bluetooth LE devices come and leave

# SYNOPSIS

**libvscpl2drv-btdetect.so** (Linux), **vscpl2drv-btdetect.dll** (Windows), **libvscpl2drv-btdetect.dylib** (macOS)

A VSCP Level II driver, loaded by the VSCP daemon (**vscpd**(8)) or the VSCP MQTT daemon (**mqttvscpd**(8)). It is configured with a JSON file. The path of that file, or the JSON itself, is **path-config** in the daemon's driver entry.

# DESCRIPTION

The driver listens for Bluetooth LE advertisements: from key tags, beacons, watches, sensors and phones. When a watched device is heard, it sends the device's *detect* events. When it has not been heard for **timeout** seconds, it sends its *leave* events.

The default events are those of a token device: **CLASS1.INFORMATION, Type=37 (Token activity)**, token type 18 (Bluetooth device) with the 6-byte address in two frames, "touched" when the device comes and "released" when it leaves, and **CLASS1.INFORMATION, Type=49 (Detect)** when it comes. Every device can have its own events, with the class, type and data given in the configuration. The data can hold tokens: **{{index}}**, **{{zone}}**, **{{subzone}}**, **{{rssi}}**, **{{txpower}}**, **{{event-code}}**, **{{token-code}}**, **{{present}}**, **{{address}}**, **{{address[0]}}**-**{{address[5]}}** and **{{name}}**.

The scanner is BlueZ over D-Bus on Linux, the WinRT advertisement watcher on Windows and CoreBluetooth on macOS.

# DAEMON CONFIGURATION

In */etc/vscp/vscpd.json*, in the **level2** list of **drivers**:

```
{
  "enable": true,
  "name": "btdetect",
  "path-driver": "/var/lib/vscp/drivers/level2/libvscpl2drv-btdetect.so",
  "path-config": "/etc/vscp/btdetect.json",
  "guid": "FF:FF:FF:FF:FF:FF:FF:F5:05:00:00:00:00:00:00:01"
}
```

On Linux the user the daemon runs as must be allowed to use BlueZ: add it to the group **bluetooth** (**sudo usermod -aG bluetooth vscp**).

# DRIVER CONFIGURATION

**devices**
: The devices to watch. Each has an **address** ("AA:BB:CC:DD:EE:FF"; on macOS the UUID the Mac gives the device) or a **name** (the advertised name, * and ? allowed), and **label**, **index**, **zone**, **subzone**, **timeout** (seconds, 60), **rssi-min** (dBm; weaker advertisements are ignored), **guid-from-address** (events get the driver GUID with the address in bytes 10-15), **detect-events** and **leave-events**.

**defaults**
: The same keys, for all devices that do not set them.

**report-all**
: Also send events for devices that are not listed (with the defaults). Default false.

**log-unknown**
: Log every device that is not watched, once, with its address, name and RSSI. Default true. This is how to find the address of a device.

**scanner**
: **adapter** (Linux, "hci0"), **cycle** (Linux, seconds between discovery restarts, 10), **power-on** (Linux, turn the adapter on, false), **active** (Windows, active scanning, true).

**retry-interval**
: Seconds between tries when scanning fails (no adapter, Bluetooth off). Default 30.

**nickname**, **mdf-url**
: Level I nickname for register access (default the last byte of the GUID) and the MDF location.

**logging**
: As for the other VSCP drivers: **file-enable-log**, **file-log-level**, **file-path**, **console-enable-log**, ...

# FILES

*/var/lib/vscp/drivers/level2/libvscpl2drv-btdetect.so*
: The driver.

*/usr/share/vscpl2drv-btdetect/btdetect.json*
: A sample configuration.

# NOTES

Phones and many watches use random Bluetooth addresses that change every few minutes for privacy. Such a device can not be followed by its address; use its advertised name if it has one. Key tags, beacons and most sensors have fixed addresses.

# SEE ALSO

**vscpd**(8), **mqttvscpd**(8), **bluetoothctl**(1)

The manual: <https://grodansparadis.github.io/vscpl2drv-btdetect>
