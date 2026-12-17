# Events

When a device comes the driver sends its *detect* events, and when it leaves its *leave* events. They have the driver's GUID (or, with `guid-from-address`, the driver's GUID with the device address in bytes 10-15).

## The default events

Unless the configuration says otherwise, the driver sends the events VSCP has for token devices such as RFID cards and iButtons.

**When a device comes:**

1. [CLASS1.INFORMATION, Type=37, Token activity](https://grodansparadis.github.io/vscp-doc-spec/#/./class1.information?id=type37), "touched", frame 0;
2. the same, frame 1;
3. [CLASS1.INFORMATION, Type=49, Detect](https://grodansparadis.github.io/vscp-doc-spec/#/./class1.information?id=type49).

**When it leaves:**

1. CLASS1.INFORMATION, Type=37, Token activity, "released", frame 0;
2. the same, frame 1.

### Token activity

| Byte | Description |
| --- | --- |
| 0 | Bits 0-1: event code, 1 = touched (the device came), 2 = released (it left). Bits 2-7: token type 18, Bluetooth device (48 bits). So 0x49 when it comes and 0x4A when it leaves. |
| 1 | Zone. |
| 2 | Subzone. |
| 3 | Frame: 0 or 1. |
| 4-7 | Frame 0: address bytes 0-3. Frame 1: address bytes 4-5. |

The address AA:BB:CC:DD:EE:FF of a device in zone 2, subzone 3 coming:

```
20,37: 0x49,0x02,0x03,0x00,0xAA,0xBB,0xCC,0xDD
20,37: 0x49,0x02,0x03,0x01,0xEE,0xFF
20,49: 0x01,0x02,0x03     (Detect: index 1, zone 2, subzone 3)
```

### Detect

| Byte | Description |
| --- | --- |
| 0 | Index. |
| 1 | Zone. |
| 2 | Subzone. |

## Your own events

`detect-events` and `leave-events`, of a device or in `defaults`, are lists of events. Each event has a class, a type and data:

```json
"detect-events": [
  { "class": 20, "type": 3, "data": [ "{{index}}", "{{zone}}", "{{subzone}}" ] },
  { "class": 1040, "type": 0, "data": [ "{{rssi}}", "{{name}}" ] }
],
"leave-events": [
  { "class": 20, "type": 4, "data": [ "{{index}}", "{{zone}}", "{{subzone}}" ] }
]
```

Here a device coming sends CLASS1.INFORMATION *On* (Type=3), and leaving sends *Off* (Type=4): a light could follow it.

Each data item is a number from 0 to 255 (`5`, `"0x2A"`), or one of these tokens:

| Token | Bytes | |
| --- | --- | --- |
| `{{index}}` | 1 | The device's index. |
| `{{zone}}` | 1 | The device's zone. |
| `{{subzone}}` | 1 | The device's subzone. |
| `{{event-code}}` | 1 | 1 when the device comes, 2 when it leaves. |
| `{{token-code}}` | 1 | Byte 0 of Token activity: 0x49 when the device comes, 0x4A when it leaves. |
| `{{rssi}}` | 1 | The signal strength of the device's last advertisement, in dBm, as a signed byte (-61 is 0xC3). |
| `{{txpower}}` | 1 | The transmit power the device advertises, in dBm, signed; 0 if it does not. |
| `{{present}}` | 1 | The number of devices present after the change. |
| `{{address}}` | 6 | The device address. |
| `{{address[0]}}`-`{{address[5]}}` | 1 | One byte of the address, 0 first: of AA:BB:CC:DD:EE:FF, `{{address[0]}}` is 0xAA. |
| `{{name}}` | the name | The advertised name, UTF-8, without a terminating zero. |

On macOS the address bytes are the last six bytes of the device's UUID.

A Level I class (below 512) takes at most 8 data bytes; the driver does not start with an event that is longer. A `{{name}}` that makes it longer is cut.

[filename](./bottom-copyright.md ':include')
