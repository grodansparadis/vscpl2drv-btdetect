# Configure the driver

The configuration is a JSON file, normally `/etc/vscp/btdetect.json`. Its path is `path-config` in the daemon's driver entry. `path-config` can also hold the JSON itself, as a string that starts with `{`.

A configuration that watches a key tag by its address and a watch by its name:

```json
{
  "defaults": {
    "zone": 1,
    "timeout": 60
  },
  "devices": [
    { "label": "Anna's keys", "address": "D4:3A:2C:01:02:03", "index": 0, "subzone": 1 },
    { "label": "Ben's watch", "name": "Galaxy Watch*", "index": 1, "subzone": 2, "rssi-min": -85 }
  ],
  "logging": {
    "file-enable-log": true,
    "file-log-level": "info",
    "file-path": "/var/log/vscp/vscpl2drv-btdetect.log"
  }
}
```

## Find the devices

Start the driver with no devices. With `log-unknown` (on by default) the log gets a line for every device it hears, once:

```
[info] Not watched: B8:06:0D:9E:B1:95 "TY", -78 dBm
[info] Not watched: B4:35:22:F4:E3:96 "SBBT-002C", -80 dBm
```

Take the address, or the name, of your device from there. To tell which line is your device, take it close to the computer (the RSSI goes up, to -40 dBm or so), or take its battery out and in. `bluetoothctl scan le` on Linux shows the same.

**Random addresses.** Phones, and many watches and earbuds, use *random* Bluetooth addresses that change every few minutes, for privacy. Such a device can not be watched by its address. Watch it by its name if it advertises one. Key tags, beacons, sensors, buttons and most fitness bands keep their address. [Good to know](./notes.md#phones-change-their-address) tells how to see which kind of address a device has.

## devices

The list of devices to watch. Each device is an object with these keys. All but `address` and `name` default to the values in `defaults`.

| Key | | |
| --- | --- | --- |
| **address** | | The Bluetooth address, `"AA:BB:CC:DD:EE:FF"` (case and `-` or `:` do not matter). On macOS, which does not give the address, the UUID the Mac gives the device, as in the log. |
| **name** | | Instead of the address: the advertised name. `*` matches any text and `?` one character, case is ignored: `"Tile*"`. Every device with the name is the same device. |
| **label** | the address or name | A name for the log. |
| **index** | `0` | Byte `{{index}}` of the events, such as byte 0 of *Detect*. |
| **zone**, **subzone** | `0`, `0` | `{{zone}}` and `{{subzone}}` of the events. |
| **timeout** | `60` | Seconds without an advertisement before the device has left. It must be longer than the time between two advertisements of the device: a few seconds for key tags and beacons, up to a minute for some sensors and buttons. A short timeout gives a quick leave event; a long one does not send a leave when a few advertisements are lost. See [Good to know](./notes.md#some-devices-advertise-seldom). |
| **rssi-min** | `-127` | Advertisements weaker than this (in dBm) are ignored: the device has to be nearer. About -60 dBm is a few metres, -90 dBm far away or behind walls. A device that moves away until it is weaker than this leaves after its timeout. |
| **guid-from-address** | `false` | The events get the driver's GUID with the device address in its last six bytes (10-15), so each device has a GUID of its own. |
| **detect-events** | see [Events](./events.md) | The events sent when the device comes. |
| **leave-events** | see [Events](./events.md) | The events sent when it leaves. `[]` sends none. |

## defaults

The same keys as a device, except `address`, `name` and `label`: the values of devices that do not set them, and of all devices with `report-all`.

## Other keys

| Key | Default | |
| --- | --- | --- |
| **report-all** | `false` | Every device the driver hears gives events, with the `defaults`. Each address is a device of its own. Mostly for testing: with phones and other random addresses, it gives many events. |
| **log-unknown** | `true` | Log each device that is not watched, once (see above). |
| **retry-interval** | `30` | Seconds between tries when scanning fails: no adapter, Bluetooth off, no access. The first failure is logged as a warning. |
| **nickname** | the last byte of the GUID | The driver's nickname for Level I register access. |
| **mdf-url** | | The MDF location in the standard registers 0xE0-0xFF, without `https://`, at most 32 characters. |
| **max-in-queue** | `32000` | The most events waiting for the daemon. |
| **simulate** | | A list of simulated devices, used instead of Bluetooth: `[{ "address": "...", "name": "...", "rssi": -60, "from": 0, "to": 30, "interval": 1000 }]` (`from` and `to` in seconds after the start, `interval` in ms). To try a configuration, and for the tests. |

## scanner

How to scan. All keys are optional.

| Key | Default | |
| --- | --- | --- |
| **adapter** | `"hci0"` | Linux: the Bluetooth adapter. `bluetoothctl list` shows them; `hci0` is the first. |
| **cycle** | `10` | Linux: seconds between restarts of discovery. BlueZ only reports a device again when its signal changes by 8 dB or more; when discovery restarts it reports every device again. Keep it below the shortest timeout. |
| **power-on** | `false` | Linux: turn the adapter on if it is off. |
| **active** | `true` | Windows: active scanning, which also gets the names devices send in their scan responses. |

## Logging

The `logging` block is the same as for the other VSCP drivers:

| Key | Default | |
| --- | --- | --- |
| **file-enable-log** | `false` | Log to a file. |
| **file-log-level** | `"info"` | `trace`, `debug`, `info`, `warn`, `error`, `critical` or `off`. |
| **file-path** | `"/var/log/vscp/vscpl2drv-btdetect.log"` | The log file. |
| **file-pattern** | `"[vscpl2drv-btdetect %c] [%^%l%$] %v"` | The [spdlog pattern](https://github.com/gabime/spdlog/wiki/3.-Custom-formatting) of a line. |
| **file-max-size** | `5242880` | The size at which the file is rotated. |
| **file-max-files** | `7` | Rotated files to keep. |
| **console-enable-log** | `false` | Log to the console (when the daemon runs in the foreground). |
| **console-log-level** | `"info"` | |
| **console-pattern** | `"[vscpl2drv-btdetect %c] [%^%l%$] %v"` | |

At `info` the log has a line for every arrival and leave:

```
[info] Arrived: Sensor (B4:35:22:F4:E3:96 "SBBT-002C", -80 dBm). 2 present.
[info] Left: Sensor (B4:35:22:F4:E3:96 "SBBT-002C", -78 dBm). 1 present.
```

[filename](./bottom-copyright.md ':include')
