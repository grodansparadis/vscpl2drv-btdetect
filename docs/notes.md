# Good to know

Things that are easy to miss, and that explain most "it does not work" cases. Each section points to where the details are.

## The adapter must have Bluetooth LE

Bluetooth LE (Low Energy) came with Bluetooth 4.0 in 2010. Older adapters, Bluetooth 2.x and 3.0, only have *classic* Bluetooth (BR/EDR). They can not hear LE advertisements at all, so the driver can not use them. Such adapters are still around as old USB dongles, and some PCs have one built in. A PC can have two adapters, an old and a new one, and then the old one may be `hci0`, the default.

Check the adapters on Linux:

```
$ bluetoothctl list
Controller 00:10:60:D0:6A:9F pc #1 [default]
Controller DC:62:79:37:57:CD pc
$ bluetoothctl show 00:10:60:D0:6A:9F | grep -E "Powered|Roles"
        Powered: yes
$ bluetoothctl show DC:62:79:37:57:CD | grep -E "Powered|Roles"
        Powered: yes
        Roles: central
        Roles: peripheral
```

An adapter with LE lists the role `central` (the role that scans). The first adapter above lists no roles: it has no LE, and it is `hci0`. With it, the driver logs:

```
Bluetooth adapter hci0 has no Bluetooth LE (it can not scan for LE devices)
```

and tries again every `retry-interval` seconds. `ls /sys/class/bluetooth` lists the adapters' names, and `busctl get-property org.bluez /org/bluez/hci1 org.bluez.Adapter1 Address` tells the address of `hci1`. Set the one with LE in the configuration:

```json
"scanner": { "adapter": "hci1" }
```

or use a Bluetooth 4.0 or newer USB dongle. The built-in Bluetooth of the Raspberry Pi 3, 4, 5 and Zero 2 W has LE. On Windows and macOS the driver uses the adapter the system uses; Macs from 2011 on have LE.

See [Install the driver](./install.md#bluetooth-access) and the `scanner` block in [Configure the driver](./configure.md#scanner).

## The daemon needs Bluetooth access

The driver runs inside the VSCP daemon, as the daemon's user, and that user must be allowed to use Bluetooth:

* **Linux:** BlueZ, the Bluetooth service, only lets root and the members of the group `bluetooth` scan. Add the daemon's user (vscp) to the group and restart the daemon: `sudo usermod -aG bluetooth vscp`. Without it the driver logs an error with "Access denied" or "not allowed" from D-Bus, and nothing is heard.
* **macOS:** the program that runs the daemon must be allowed in *System Settings, Privacy & Security, Bluetooth*. macOS asks the first time; when the answer was no, the driver logs "no Bluetooth access".
* **Windows:** Bluetooth must be on in *Settings, Bluetooth & devices*. Normally no other permission is needed.

See [Install the driver](./install.md).

## Phones change their address

Every Bluetooth device has an address of six bytes, like `B4:35:22:F4:E3:96`. There are three kinds:

| Kind | First hex digit | Changes |
| --- | --- | --- |
| Public: given by the maker, like a network card's MAC address | any | Never |
| Random static | C, D, E or F | When the device is reset or gets a new battery, otherwise never |
| Random private (resolvable) | 4, 5, 6 or 7 | Every few minutes (about every 15 minutes) |

Phones (iPhone and Android), and many smart watches, earbuds and laptops, use *private* addresses, so that they can not be followed from place to place. That is also why the driver can not follow them: every few minutes such a device has a new address, and to the driver it is a new device. Only the devices it is paired with can tell who it is, with a key the driver does not have.

What to do:

* **Use a device that keeps its address.** Most simple key tags and beacons (iBeacon, Eddystone), sensors and buttons (such as Shelly BLU, RuuviTag and Xiaomi thermometers), and many fitness bands have a public or random static address. Trackers made to find lost things through a phone network (AirTag and the like) change their address too.
* **Watch by name.** A device that advertises a name, the same each time, can be watched by `"name"` (with `*` and `?`). Phones mostly do not advertise a name.
* **Find out what a device does:** set `"log-unknown": true` (the default) and look at the log for a while. A device with a fixed address is logged once, as `Not watched: B4:35:22:F4:E3:96 "SBBT-002C", -78 dBm`. A device with private addresses shows up again and again with new addresses, starting with 4-7.

`report-all` gives events for every address heard, so with phones around it gives many. On macOS the driver never sees the address: macOS gives each device a UUID instead, and that is what the configuration and the log use.

See [Find the devices](./configure.md#find-the-devices).

## Some devices advertise seldom

A device "leaves" when it has not been heard for its `timeout`. The timeout must be longer than the time between the device's advertisements, with room for some that are lost:

* key tags, beacons and fitness bands: mostly every 0.1-2 seconds;
* sensors: every few seconds to a minute;
* battery buttons such as the Shelly BLU Button: every 20-40 seconds when nobody presses them.

A timeout that is too short makes the device come and leave all the time. That is what happened in the example in [Use the driver](./using.md#see-the-events): a button with a 15 second timeout "left" between two of its advertisements. The default, 60 seconds, suits most devices; for battery buttons and sensors use 120 or more. Reading the device's *seconds since last heard* register now and then shows how long it stays silent ([Registers](./registers.md)).

On Linux, BlueZ only reports a device again when its signal changes by 8 dB or more. So the driver restarts the scan every `cycle` seconds (10 by default), and then BlueZ reports every device again. Keep `cycle` below the shortest timeout.

See `timeout` in [Configure the driver](./configure.md#devices).

## How the driver scans

The driver uses the Bluetooth API that comes with each system, and no extra library:

* **Linux:** BlueZ over the system D-Bus, with sd-bus from libsystemd (the package `libsystemd0`, which every systemd system has). BlueZ must run (the package `bluez`).
* **Windows:** the WinRT `BluetoothLEAdvertisementWatcher`, in Windows 10 version 2004 and newer.
* **macOS:** CoreBluetooth.

Libraries that wrap all three exist. The most used, SimpleBLE, now has a license (Noncommercial Source License) that does not allow commercial use, and not use in CI builds, without a paid license. The driver is MIT and may be used for anything, so it has its own small scanners instead, one source file for each system (`src/scanner-bluez.cpp`, `src/scanner-winrt.cpp`, `src/scanner-corebluetooth.mm`).

The Windows scanner is C++/WinRT, which needs C++20; that one file is compiled as C++20, the rest of the driver as C++17. See [Build the driver from source](./build.md#windows).

## What has been tested

* **Linux:** tested in the VSCP daemon against real devices (a device that advertises often and a Shelly BLU Button), with an adapter with LE and with one without.
* **Windows and macOS:** built in CI, and on macOS the tests run there (with a simulated scanner, see [Tests](./build.md#tests)). They have not yet been run against Bluetooth devices.

Please report how it works on Windows and macOS, and any problem, as an [issue on GitHub](https://github.com/grodansparadis/vscpl2drv-btdetect/issues).

[filename](./bottom-copyright.md ':include')
