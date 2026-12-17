# Registers

The driver's registers tell which devices are present. The register space is that of a Level II node: 32-bit addresses, with the standard registers at 0xFFFFFF80-0xFFFFFFFF. Only the user id and the page select registers can be written.

## The driver

| Register | Description |
| --- | --- |
| 0x00 | Status. Bit 0: scanning. Bit 1: `report-all` is on. Bit 7: scanning failed (no adapter, Bluetooth off, no access) and the driver waits `retry-interval` seconds to try again. |
| 0x01 | The number of devices present: listed devices, and others with `report-all`. |
| 0x02 | The number of listed devices (`devices` in the configuration). |
| 0x03 | The nickname for Level I register access. |
| 0x04-0x07 | Advertisements received since the driver started, 32 bits, MSB first. |

## The listed devices

Device *n* is the *n*-th in the `devices` list, from 0. The driver takes up to 256 devices.

| Register | Description |
| --- | --- |
| 0x1000 + *n* | 1 if device *n* is present, 0 if not. |
| 0x1100 + *n* | The RSSI of device *n* when it was last heard, in dBm, a signed byte (0xB2 is -78). 0 if it has not been heard. |
| 0x1200 + 4 × *n* | Seconds since device *n* was last heard, 32 bits, MSB first. 0xFFFFFFFF if it has not been heard since the driver started. |

So with four devices, `0x1000`-`0x1003` say who is home.

## Standard registers

| Register | Description |
| --- | --- |
| 0xFFFFFF80 | Alarm status: 0. |
| 0xFFFFFF81-0xFFFFFF82 | VSCP specification version: 1.6. |
| 0xFFFFFF84-0xFFFFFF88 | User id, read and write. |
| 0xFFFFFF91 | Nickname. |
| 0xFFFFFF92-0xFFFFFF93 | Page select (Level I), read and write. |
| 0xFFFFFF94-0xFFFFFF96 | Driver version: major (year), minor (month), release. |
| 0xFFFFFFD0-0xFFFFFFDF | The driver's GUID. |
| 0xFFFFFFE0-0xFFFFFFFF | The MDF URL (`mdf-url`). |

The module description file (MDF), [mdf/vscpl2drv-btdetect.json](https://github.com/grodansparadis/vscpl2drv-btdetect/blob/master/mdf/vscpl2drv-btdetect.json), describes the registers of the first 16 devices.

## Level II

A read is CLASS2.PROTOCOL, Type=1 (READ_REGISTER), to the driver:

| Byte | Description |
| --- | --- |
| 0-15 | The driver's GUID. |
| 16-19 | The first register, MSB first. |
| 20-21 | The number of registers, MSB first, at most 508. |

The answer is CLASS2.PROTOCOL, Type=3 (READ_WRITE_RESPONSE): the register in bytes 0-3, then the values.

## Level I

Level I tools reach the registers in pages of 128 registers: Level II register = page × 0x80 + offset, for offsets 0x00-0x7F. Offsets 0x80-0xFF are the standard registers on every page.

* Page 0: the driver (0x00-0x07).
* Pages 0x20-0x21: present (0x1000-0x10FF).
* Pages 0x22-0x23: RSSI (0x1100-0x11FF).
* Pages 0x24-0x2B: seconds since last heard (0x1200-0x15FF).

The driver answers CLASS1.PROTOCOL, Type=9 (read register) and Type=11 (write register) with its nickname, on the page set in the page select registers, and Type=37 (extended page read) and Type=38 (extended page write), which carry the page. They can also come as CLASS2.LEVEL1.PROTOCOL, with the driver's GUID in bytes 0-15.

[filename](./bottom-copyright.md ':include')
