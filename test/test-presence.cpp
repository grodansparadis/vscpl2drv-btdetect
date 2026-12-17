// test-presence.cpp
//
// Unit tests of src/presence.cpp: configuration, matching, RSSI limits,
// timeouts and the event templates.
//
// This file is part of the VSCP (https://www.vscp.org)
//
// The MIT License (MIT)
//
// Copyright (C) 2000-2026 Ake Hedman and contributors,
// the VSCP project <info@vscp.org>
//
// SPDX-License-Identifier: MIT
//

#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

#include "presence.h"

using namespace bt;
using json = nlohmann::json;

static int g_failures = 0;

#define CHECK(cond, msg)                                                                                               \
  do {                                                                                                                 \
    if (cond) {                                                                                                        \
      printf("  ok   %s\n", msg);                                                                                      \
    }                                                                                                                  \
    else {                                                                                                             \
      printf("  FAIL %s (line %d)\n", msg, __LINE__);                                                                  \
      g_failures++;                                                                                                    \
    }                                                                                                                  \
  } while (0)

static Advert
adv(const std::string &address, int rssi, const std::string &name = "")
{
  Advert a;
  a.address = address;
  a.rssi    = rssi;
  a.name    = name;
  return a;
}

static bool
bytesEqual(const std::vector<uint8_t> &v, const std::vector<uint8_t> &expect)
{
  return v == expect;
}

static void
testAddresses(void)
{
  printf("Addresses and names\n");
  CHECK(normalizeAddress("aa:bb:cc:dd:ee:ff") == "AA:BB:CC:DD:EE:FF", "upper case");
  CHECK(normalizeAddress("aa-bb-cc-dd-ee-ff") == "AA:BB:CC:DD:EE:FF", "dashes");
  CHECK(normalizeAddress("aabbccddeeff") == "AA:BB:CC:DD:EE:FF", "no separators");
  CHECK(normalizeAddress("1b2c3d4e-0000-1111-2222-a1b2c3d4e5f6") == "1B2C3D4E-0000-1111-2222-A1B2C3D4E5F6",
        "a UUID (macOS) as it is, upper case");
  uint8_t b[6];
  CHECK(addressBytes("AA:BB:CC:DD:EE:0F", b) && b[0] == 0xAA && b[5] == 0x0F, "address bytes");
  CHECK(addressBytes("1B2C3D4E-0000-1111-2222-A1B2C3D4E5F6", b) && b[0] == 0xA1 && b[5] == 0xF6,
        "UUID: its last six bytes");
  CHECK(!addressBytes("no address", b), "not an address");
  CHECK(globMatch("Tile*", "tile mate") && globMatch("*watch?", "Galaxy Watch4") && !globMatch("Tile", "Tiles"),
        "name patterns");
}

static void
testConfig(void)
{
  printf("Configuration\n");
  Config cfg;
  std::string err;
  CHECK(parseConfig(json::object(), cfg, err), "empty configuration");
  CHECK(cfg.defaults.detect.size() == 3 && cfg.defaults.leave.size() == 2, "default events");
  CHECK(cfg.devices.empty() && !cfg.bReportAll, "no devices, no report-all");

  json j = json::parse(R"({
    "defaults": { "zone": 3, "timeout": 20, "rssi-min": -90 },
    "devices": [
      { "address": "aa:bb:cc:dd:ee:ff", "label": "Keys", "subzone": 4 },
      { "name": "Tile*", "zone": 7, "timeout": 5,
        "detect-events": [ { "class": 10, "type": 6, "data": [ "{{index}}", "{{zone}}", "{{subzone}}", "0x2A" ] } ],
        "leave-events": [] }
    ]
  })");
  CHECK(parseConfig(j, cfg, err), "devices");
  CHECK(cfg.devices[0].address == "AA:BB:CC:DD:EE:FF" && cfg.devices[0].label == "Keys", "address and label");
  CHECK(cfg.devices[0].zone == 3 && cfg.devices[0].subzone == 4 && cfg.devices[0].timeout == 20 &&
          cfg.devices[0].rssiMin == -90,
        "defaults are inherited");
  CHECK(cfg.devices[1].label == "Tile*" && cfg.devices[1].zone == 7 && cfg.devices[1].timeout == 5,
        "label from the name, own zone and timeout");
  CHECK(cfg.devices[1].detect.size() == 1 && cfg.devices[1].leave.empty(), "own events, no leave events");

  CHECK(!parseConfig(json::parse(R"({"devices":[{"zone":1}]})"), cfg, err), "a device needs an address or name");
  CHECK(!parseConfig(json::parse(R"({"devices":[{"address":"1","zone":300}]})"), cfg, err), "zone out of range");
  CHECK(!parseConfig(json::parse(R"({"defaults":{"detect-events":[{"class":20,"type":49,"data":["{{bogus}}"]}]}})"),
                     cfg,
                     err) &&
          err.find("bogus") != std::string::npos,
        "unknown token");
  CHECK(!parseConfig(json::parse(R"({"defaults":{"detect-events":[{"class":20,"type":49,"data":[1,2,3,4,5,6,"{{address}}"]}]}})"),
                     cfg,
                     err) &&
          err.find("Level I") != std::string::npos,
        "Level I event with more than 8 bytes");
  CHECK(parseConfig(json::parse(R"({"defaults":{"detect-events":[{"class":1040,"type":0,"data":[1,2,3,4,5,6,"{{address}}","{{name}}"]}]}})"),
                    cfg,
                    err),
        "Level II event with more bytes");
  CHECK(!parseConfig(json::parse(R"({"defaults":{"detect-events":[{"class":20,"type":49,"data":[256]}]}})"), cfg, err),
        "a byte is 0-255");
}

static void
testTracker(void)
{
  printf("Tracker\n");
  Config cfg;
  std::string err;
  parseConfig(json::parse(R"({
    "devices": [
      { "address": "AA:BB:CC:DD:EE:FF", "timeout": 10, "rssi-min": -80 },
      { "name": "Tile*", "timeout": 5 }
    ]
  })"),
              cfg,
              err);
  Tracker t(cfg);

  auto c = t.onAdvert(adv("aa:bb:cc:dd:ee:ff", -85), 0);
  CHECK(c.empty() && t.presentCount() == 0, "too weak: ignored");
  c = t.onAdvert(adv("aa:bb:cc:dd:ee:ff", -70), 1000);
  CHECK(c.size() == 1 && c[0].bArrive && c[0].pdev == &cfg.devices[0] && c[0].nPresent == 1, "arrives");
  c = t.onAdvert(adv("AA:BB:CC:DD:EE:FF", -60), 2000);
  CHECK(c.empty(), "seen again: no new arrival");
  CHECK(t.onAdvert(adv("11:22:33:44:55:66", -40), 2000).empty(), "unknown device ignored");

  // A name in one advertisement, none in the next (scan response)
  c = t.onAdvert(adv("01:02:03:04:05:06", -50, "Tile Mate"), 2500);
  CHECK(c.size() == 1 && c[0].pdev == &cfg.devices[1] && c[0].adv.name == "Tile Mate", "arrives by name");
  CHECK(t.onAdvert(adv("01:02:03:04:05:06", -50), 6000).empty(), "name remembered");

  CHECK(t.tick(10000).empty(), "both still present at 10 s");
  c = t.tick(11000);
  CHECK(c.size() == 1 && c[0].pdev == &cfg.devices[1] && !c[0].bArrive && c[0].nPresent == 1,
        "Tile left 5 s after its last advertisement");
  c = t.tick(12000);
  CHECK(c.size() == 1 && c[0].pdev == &cfg.devices[0] && !c[0].bArrive && c[0].nPresent == 0,
        "keys left 10 s after their last advertisement");
  CHECK(t.tick(20000).empty(), "nothing more");

  Tracker::DeviceState st = t.deviceState(0);
  CHECK(!st.bPresent && st.lastSeen == 2000 && st.rssi == -60, "device state");
  CHECK(t.deviceState(5).lastSeen == -1, "no such device");

  c = t.onAdvert(adv("aa:bb:cc:dd:ee:ff", -70), 30000);
  CHECK(c.size() == 1 && c[0].bArrive, "comes back");

  // report-all
  Config all;
  parseConfig(json::parse(R"({"report-all": true, "defaults": {"timeout": 3}})"), all, err);
  Tracker ta(all);
  CHECK(ta.onAdvert(adv("11:22:33:44:55:66", -40), 0).size() == 1, "report-all: any device arrives");
  CHECK(ta.onAdvert(adv("11:22:33:44:55:77", -40), 0).size() == 1 && ta.presentCount() == 2,
        "report-all: each address on its own");
  CHECK(ta.tick(3000).size() == 2, "report-all: both leave");
}

static void
testEvents(void)
{
  printf("Events\n");
  Config cfg;
  std::string err;
  parseConfig(json::parse(R"({"devices":[{"address":"AA:BB:CC:DD:EE:FF","index":2,"zone":5,"subzone":6}]})"), cfg, err);
  const Device &d = cfg.devices[0];

  Context ctx;
  ctx.pdev     = &d;
  ctx.adv      = adv("AA:BB:CC:DD:EE:FF", -61, "Keys");
  ctx.bArrive  = true;
  ctx.nPresent = 1;

  std::vector<uint8_t> data;
  // Token activity, Bluetooth (18), touched (1): 18 << 2 | 1 = 0x49
  CHECK(buildData(d.detect[0], ctx, data, err) &&
          bytesEqual(data, { 0x49, 5, 6, 0, 0xAA, 0xBB, 0xCC, 0xDD }),
        "token activity, frame 0");
  CHECK(buildData(d.detect[1], ctx, data, err) && bytesEqual(data, { 0x49, 5, 6, 1, 0xEE, 0xFF }),
        "token activity, frame 1");
  CHECK(d.detect[2].vscpClass == 20 && d.detect[2].vscpType == 49 && buildData(d.detect[2], ctx, data, err) &&
          bytesEqual(data, { 2, 5, 6 }),
        "detect");
  ctx.bArrive = false;
  CHECK(buildData(d.leave[0], ctx, data, err) && data[0] == 0x4A, "token activity, released");

  EventSpec spec;
  spec.vscpClass = 1040;
  spec.data      = { "{{rssi}}", "{{txpower}}", "{{present}}", "{{event-code}}", "{{name}}", "{{address}}" };
  ctx.adv.bTxPower = true;
  ctx.adv.txPower  = -8;
  CHECK(buildData(spec, ctx, data, err) &&
          bytesEqual(data, { 0xC3, 0xF8, 1, 2, 'K', 'e', 'y', 's', 0xAA, 0xBB, 0xCC, 0xDD, 0xEE, 0xFF }),
        "rssi, txpower, present, event code, name, address");

  spec.vscpClass = 20;
  spec.data      = { "1", "{{name}}" };
  ctx.adv.name   = "A long device name";
  CHECK(buildData(spec, ctx, data, err) && data.size() == 8, "a long name is cut to 8 bytes (Level I)");
}

int
main(void)
{
  testAddresses();
  testConfig();
  testTracker();
  testEvents();
  printf("%s: %d failure(s)\n", g_failures ? "FAILED" : "PASSED", g_failures);
  return g_failures ? 1 : 0;
}
