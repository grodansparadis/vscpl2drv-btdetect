#!/usr/bin/env python3
"""Writes mdf/vscpl2drv-btdetect.json, the module description of the driver.

Run from the repository root after a change of the register map
(src/btdetectobj.cpp) or the events: python3 scripts/make-mdf.py
"""

import json
import re

version = {}
for line in open("src/version.h"):
    m = re.match(r"#define (MAJOR|MINOR|RELEASE)_VERSION (\d+)", line)
    if m:
        version[m.group(1)] = m.group(2)
VERSION = "%s.%s.%s" % (version["MAJOR"], version["MINOR"], version["RELEASE"])
DOCS = "https://grodansparadis.github.io/vscpl2drv-btdetect"
INFO = [{"en": DOCS + "/#/registers"}]
LISTED = 16  # Listed devices described in the MDF (the driver takes 256)


def en(text):
    return [{"en": text}]


def reg(name, offset, desc):
    return {"name": name, "page": 0, "offset": offset, "span": 1, "width": 8, "access": "r",
            "type": "std", "default": "0", "min": 0, "max": 255, "fgcolor": "0x0",
            "bgcolor": "0xF0F0F0", "description": en(desc), "infourl": INFO}


def var(name, typ, offset, desc):
    return {"name": name, "type": typ, "default": "0", "page": 0, "offset": offset, "access": "r",
            "fgcolor": "0x0", "bgcolor": "0xF0F0F0", "description": en(desc), "infourl": INFO}


registers = [
    reg("Status", 0x00, "Bit 0: scanning. Bit 1: report-all. Bit 7: scanning failed (no adapter, Bluetooth "
        "off) and the driver waits to try again."),
    reg("Present", 0x01, "Number of devices present (listed devices, and others with report-all)."),
    reg("Listed", 0x02, "Number of listed devices (\"devices\" in the configuration)."),
    reg("Nickname", 0x03, "Nickname for Level I register access."),
]
for n in range(LISTED):
    registers.append(reg("Device %d present" % n, 0x1000 + n, "1 if listed device %d is present, 0 if not." % n))
    registers.append(reg("Device %d RSSI" % n, 0x1100 + n,
                         "Listed device %d: signal strength (dBm, signed) when it was last heard of." % n))

remotevars = [var("Advertisements", "uint32_t", 0x04, "Advertisements received since the driver started.")]
for n in range(LISTED):
    remotevars.append(var("Device %d last seen" % n, "uint32_t", 0x1200 + 4 * n,
                          "Seconds since listed device %d was last heard of; 0xFFFFFFFF never." % n))


def token(dir, what):
    return {"name": "Token activity (%s)" % what, "class": 20, "type": 37, "priority": 3, "dir": dir,
            "description": en("CLASS1.INFORMATION, Type=37, the default %s event: token type 18 (Bluetooth "
                              "device, 48 bits), event code %s, the address in two frames." %
                              ("arrival" if what == "touched" else "leave", "1 (touched)" if what == "touched"
                               else "2 (released)")),
            "data": [
                {"name": "code", "offset": 0, "description": en("Bits 0-1: event code. Bits 2-7: 18, Bluetooth.")},
                {"name": "zone", "offset": 1, "description": en("Zone of the device.")},
                {"name": "subzone", "offset": 2, "description": en("Subzone of the device.")},
                {"name": "frame", "offset": 3, "description": en("Frame: 0 (address bytes 0-3), 1 (bytes 4-5).")},
                {"name": "token", "offset": 4, "description": en("Address bytes.")},
            ]}


events = [
    token("out", "touched"),
    token("out", "released"),
    {"name": "Detect", "class": 20, "type": 49, "priority": 3, "dir": "out",
     "description": en("CLASS1.INFORMATION, Type=49, the default arrival event."),
     "data": [
         {"name": "index", "offset": 0, "description": en("Index of the device.")},
         {"name": "zone", "offset": 1, "description": en("Zone of the device.")},
         {"name": "subzone", "offset": 2, "description": en("Subzone of the device.")},
     ]},
    {"name": "Read register", "class": 1024, "type": 1, "priority": 3, "dir": "in",
     "description": en("CLASS2.PROTOCOL, Type=1. Reads up to 508 registers."), "data": []},
    {"name": "Read/write response", "class": 1024, "type": 3, "priority": 3, "dir": "out",
     "description": en("CLASS2.PROTOCOL, Type=3. Answer to a Level II register read or write."), "data": []},
]

mdf = {"module": {
    "name": "vscpl2drv-btdetect",
    "copyright": "(C) Ake Hedman, the VSCP project 2026",
    "level": 2,
    "model": "A",
    "version": VERSION,
    "changed": "2026-12-17",
    "buffersize": 512,
    "description": en("VSCP Level II driver that sends events when Bluetooth LE devices come near and when they "
                      "leave: key tags, beacons, watches, sensors. The events are configurable; the default is "
                      "CLASS1.INFORMATION Token activity and Detect. The registers show which listed devices are "
                      "present."),
    "infourl": en(DOCS),
    "manufacturer": {
        "name": "the VSCP project",
        "address": {"street": "Brattbergavägen 17", "city": "Los", "town": "", "region": "", "postcode": "82770",
                    "state": "", "country": "Sweden"},
        "telephone": [],
        "email": [{"address": "info@vscp.org", "description": en("General email")}],
        "web": [{"address": "https://www.vscp.org", "description": en("VSCP")}],
    },
    "boot": {"algorithm": 0, "blocksize": 0, "blockcount": 0},
    "files": [{"picture": []}, {"video": []}, {"manual": [
        {"name": "Manual", "path": DOCS, "format": "html", "language": "en", "date": "2026-12-17",
         "description": en("Documentation")},
        {"name": "Manual (PDF)",
         "path": "https://github.com/grodansparadis/vscpl2drv-btdetect/releases/download/docs-latest/vscpl2drv-btdetect.pdf",
         "format": "pdf", "language": "en", "date": "2026-12-17", "description": en("The whole manual as a PDF")}]}],
    "registers": registers,
    "remotevars": remotevars,
    "dmatrix": {"level": 2, "start-page": 0, "start-offset": 0, "rowcount": 0, "rowsize": 0, "action": []},
    "events": events,
    "alarm": [],
}}

with open("mdf/vscpl2drv-btdetect.json", "w", encoding="utf-8") as f:
    json.dump(mdf, f, indent=2, ensure_ascii=False)
    f.write("\n")
print("mdf/vscpl2drv-btdetect.json: %d registers, %d remote variables" % (len(registers), len(remotevars)))
