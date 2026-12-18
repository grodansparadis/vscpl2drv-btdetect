# Use the driver

## See the events

Log in to the VSCP daemon's tcp/ip interface and enter the receive loop:

```
$ telnet localhost 9598
user admin
pass secret
rcvloop
```

With a sensor watched by its address (zone 2, subzone 3, index 1, a timeout of 15 seconds), the driver sends, as it comes:

```
352,20,37,1,,1797546132488783000,FF:FF:FF:FF:FF:FF:FF:F5:01:00:00:00:00:00:00:2A,0x49,0x02,0x03,0x00,0xB4,0x35,0x22,0xF4
352,20,37,1,,1797546132488792000,FF:FF:FF:FF:FF:FF:FF:F5:01:00:00:00:00:00:00:2A,0x49,0x02,0x03,0x01,0xE3,0x96
352,20,49,1,,1797546132488793000,FF:FF:FF:FF:FF:FF:FF:F5:01:00:00:00:00:00:00:2A,0x01,0x02,0x03
```

Token activity "touched" (0x49) with the address B4:35:22:F4:E3:96 in two frames, and Detect. When it has not been heard for 15 seconds:

```
352,20,37,1,,1797546163765884000,FF:FF:FF:FF:FF:FF:FF:F5:01:00:00:00:00:00:00:2A,0x4A,0x02,0x03,0x00,0xB4,0x35,0x22,0xF4
352,20,37,1,,1797546163765895000,FF:FF:FF:FF:FF:FF:FF:F5:01:00:00:00:00:00:00:2A,0x4A,0x02,0x03,0x01,0xE3,0x96
```

Token activity "released" (0x4A).

This sensor, a button, only advertises every 20-40 seconds, so with a 15 second timeout it "left" between its advertisements. A timeout of 60 seconds or more suits it.

## Read the registers

Is device 0 present? Read register 0x1000 of the driver (its GUID, the register, one register):

```
send 0,1024,1,0,,0,-,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xF5,0x01,0x00,0x00,0x00,0x00,0x00,0x00,0x2A,0x00,0x00,0x10,0x00,0x00,0x01
```

The answer, CLASS2.PROTOCOL Type=3, has the register and the value, 1:

```
352,1024,3,1,,...,FF:FF:FF:FF:FF:FF:FF:F5:01:00:00:00:00:00:00:2A,0x00,0x00,0x10,0x00,0x01
```

See [Registers](./registers.md).

## Ideas

* **Someone came home.** A key tag on each key ring, each a listed device. A decision matrix turns the hall light on at *Detect*, and the alarm off when the first one comes.
* **The car is in the garage.** A beacon in the car; *Token activity* touched and released tell when it comes and goes.
* **Presence in a room.** A Raspberry Pi with the driver in each room, and `rssi-min` so that only near devices count.
* **Lights that follow.** Own events: CLASS1.INFORMATION On when a device comes, Off when it leaves (see [Events](./events.md)).

## When nothing comes

[Good to know](./notes.md) explains the most common causes in more detail.

* Look in the driver's log. A device that is not watched is logged once (`Not watched: ...`), with its address and RSSI. If the log has none, no advertisements are heard.
* "has no Bluetooth LE": the adapter is too old. Use another (`"adapter": "hci1"`), or a Bluetooth 4.0 or newer dongle.
* "is off": turn it on with `bluetoothctl power on`, or set `"power-on": true`.
* "Access denied" or "not allowed": the daemon's user is not in the group `bluetooth` (Linux), or the program has no Bluetooth access (macOS).
* A device that comes and leaves all the time advertises less often than its timeout. Raise the timeout.
* A phone that is never recognized uses random addresses. Watch it by name, or use a key tag.

[filename](./bottom-copyright.md ':include')
