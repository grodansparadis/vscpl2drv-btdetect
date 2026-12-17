// test-driver.cpp
//
// Loads the built driver with dlopen and runs it with the simulated scanner
// (the "simulate" list of the configuration), so no Bluetooth hardware is
// needed. Checks:
//
//   - the arrival events of a watched device (token activity, detect)
//   - the leave events after its timeout
//   - that unknown devices give no events, and that report-all does
//   - guid-from-address and own event templates
//   - Level II register reads (presence, RSSI)
//
// Usage: test-driver <driver>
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

#include <dlfcn.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <deque>
#include <string>
#include <thread>
#include <vector>

#include <canal.h>
#include <vscp.h>

typedef long (*fnOpen)(const char *, const char *);
typedef int (*fnClose)(long);
typedef int (*fnWrite)(long, const vscpEvent *, unsigned long);
typedef int (*fnRead)(long, vscpEvent *, unsigned long);

static fnOpen pOpen;
static fnClose pClose;
static fnWrite pWrite;
static fnRead pRead;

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

static const uint8_t GUID[16] = { 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xF5,
                                  0x05, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x07 };

struct Event {
  uint16_t vclass = 0;
  uint16_t vtype  = 0;
  std::vector<uint8_t> data;
  uint8_t guid[16];
  double at = 0; // Seconds after the driver was opened
};

static std::chrono::steady_clock::time_point g_t0;

static bool
readEvent(long h, Event &ev, unsigned long timeout)
{
  vscpEvent e;
  memset(&e, 0, sizeof(e));
  if (CANAL_ERROR_SUCCESS != pRead(h, &e, timeout)) {
    return false;
  }
  ev.vclass = e.vscp_class;
  ev.vtype  = e.vscp_type;
  ev.data.assign(e.pdata, e.pdata + e.sizeData);
  memcpy(ev.guid, e.GUID, 16);
  ev.at = std::chrono::duration<double>(std::chrono::steady_clock::now() - g_t0).count();
  delete[] e.pdata;
  return true;
}

// All events for some seconds
static std::vector<Event>
collect(long h, double seconds)
{
  std::vector<Event> v;
  const auto end = std::chrono::steady_clock::now() + std::chrono::duration<double>(seconds);
  while (std::chrono::steady_clock::now() < end) {
    Event e;
    if (readEvent(h, e, 100)) {
      v.push_back(e);
    }
  }
  return v;
}

static long
openDriver(const std::string &config)
{
  g_t0 = std::chrono::steady_clock::now();
  return pOpen(config.c_str(), reinterpret_cast<const char *>(GUID));
}

static const Event *
find(const std::vector<Event> &v, uint16_t vclass, uint16_t vtype, int nth = 0)
{
  for (const auto &e : v) {
    if (e.vclass == vclass && e.vtype == vtype && 0 == nth--) {
      return &e;
    }
  }
  return nullptr;
}

static void
send(long h, uint16_t vclass, uint16_t vtype, const std::vector<uint8_t> &data)
{
  vscpEvent e;
  memset(&e, 0, sizeof(e));
  e.vscp_class = vclass;
  e.vscp_type  = vtype;
  e.sizeData   = static_cast<uint16_t>(data.size());
  e.pdata      = const_cast<uint8_t *>(data.data());
  pWrite(h, &e, 0);
}

static std::vector<uint8_t>
readRegs(long h, uint32_t reg, uint16_t count)
{
  std::vector<uint8_t> d(GUID, GUID + 16);
  for (int i = 3; i >= 0; i--) {
    d.push_back(static_cast<uint8_t>(reg >> (8 * i)));
  }
  d.push_back(static_cast<uint8_t>(count >> 8));
  d.push_back(static_cast<uint8_t>(count));
  send(h, 1024, 1, d);
  const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(3);
  while (std::chrono::steady_clock::now() < end) {
    Event e;
    if (readEvent(h, e, 100) && e.vclass == 1024 && e.vtype == 3 && e.data.size() >= 4) {
      return std::vector<uint8_t>(e.data.begin() + 4, e.data.end());
    }
  }
  return {};
}

static void
testWatched(void)
{
  printf("A watched device comes and leaves\n");
  // The key tag advertises from 0.5 s to 2.5 s; timeout 2 s: it leaves at about 4.5 s.
  // A stranger advertises all the time, and is not watched.
  const std::string config = R"({
    "devices": [ { "label": "Keys", "address": "aa:bb:cc:dd:ee:ff", "index": 3, "zone": 5, "subzone": 6, "timeout": 2 } ],
    "simulate": [
      { "address": "AA:BB:CC:DD:EE:FF", "name": "Keys", "rssi": -61, "from": 0.5, "to": 2.5, "interval": 200 },
      { "address": "11:22:33:44:55:66", "rssi": -40, "interval": 300 }
    ],
    "logging": { "console-enable-log": true, "console-log-level": "info" }
  })";
  long h = openDriver(config);
  CHECK(h != 0, "open");
  if (!h) {
    return;
  }

  // Registers while it is present
  std::this_thread::sleep_for(std::chrono::milliseconds(1500));
  std::vector<uint8_t> r = readRegs(h, 0, 8);
  CHECK(r.size() == 8 && (r[0] & 0x01) && r[1] == 1 && r[2] == 1 && r[3] == 7, "status, present, listed, nickname");
  r = readRegs(h, 0x1000, 1);
  CHECK(r.size() == 1 && r[0] == 1, "device 0 present (0x1000)");
  r = readRegs(h, 0x1100, 1);
  CHECK(r.size() == 1 && static_cast<int8_t>(r[0]) == -61, "device 0 RSSI (0x1100)");
  r = readRegs(h, 0x1200, 8);
  CHECK(r.size() == 8 && r[0] == 0 && r[3] <= 1 && r[4] == 0xFF, "seconds since seen; device 1 never");

  std::vector<Event> v = collect(h, 4.5);
  const Event *t0 = find(v, 20, 37, 0);
  const Event *t1 = find(v, 20, 37, 1);
  const Event *d  = find(v, 20, 49);
  // readRegs passed over the arrival events (testArrival checks them):
  // what comes now is the leave
  CHECK(nullptr == d, "no second arrival");
  CHECK(t0 && t0->data == std::vector<uint8_t>({ 0x4A, 5, 6, 0, 0xAA, 0xBB, 0xCC, 0xDD }),
        "token activity released, frame 0");
  CHECK(t1 && t1->data == std::vector<uint8_t>({ 0x4A, 5, 6, 1, 0xEE, 0xFF }), "token activity released, frame 1");
  CHECK(t0 && t0->at > 4.0 && t0->at < 5.5, "left about 2 s after the last advertisement");
  CHECK(t0 && 0 == memcmp(t0->guid, GUID, 16), "driver GUID");
  CHECK(v.size() == 2, "no events for the stranger");
  r = readRegs(h, 0x1000, 1);
  CHECK(r.size() == 1 && r[0] == 0, "device 0 not present");
  pClose(h);
}

static void
testArrival(void)
{
  printf("Arrival events\n");
  const std::string config = R"({
    "devices": [ { "address": "AA:BB:CC:DD:EE:FF", "index": 3, "zone": 5, "subzone": 6, "timeout": 1 } ],
    "simulate": [ { "address": "AA:BB:CC:DD:EE:FF", "rssi": -61, "from": 0.2, "to": 0.5, "interval": 100 } ]
  })";
  long h = openDriver(config);
  CHECK(h != 0, "open");
  if (!h) {
    return;
  }
  std::vector<Event> v = collect(h, 2.5);
  CHECK(v.size() == 5, "three arrival and two leave events");
  if (v.size() == 5) {
    CHECK(v[0].vclass == 20 && v[0].vtype == 37 &&
            v[0].data == std::vector<uint8_t>({ 0x49, 5, 6, 0, 0xAA, 0xBB, 0xCC, 0xDD }),
          "token activity touched, frame 0");
    CHECK(v[1].vtype == 37 && v[1].data == std::vector<uint8_t>({ 0x49, 5, 6, 1, 0xEE, 0xFF }),
          "token activity touched, frame 1");
    CHECK(v[2].vclass == 20 && v[2].vtype == 49 && v[2].data == std::vector<uint8_t>({ 3, 5, 6 }), "detect");
    CHECK(v[0].at < 0.6, "arrival at once");
    CHECK(v[3].data[0] == 0x4A && v[4].data[0] == 0x4A && v[3].at > 1.3, "leave after the timeout");
  }
  pClose(h);
}

static void
testReportAll(void)
{
  printf("report-all, own events, guid-from-address\n");
  const std::string config = R"({
    "report-all": true,
    "defaults": {
      "timeout": 60, "guid-from-address": true, "rssi-min": -70,
      "detect-events": [ { "class": 1040, "type": 0, "data": [ "{{rssi}}", "{{present}}", "{{name}}" ] } ],
      "leave-events": []
    },
    "simulate": [
      { "address": "01:02:03:04:05:06", "name": "Watch", "rssi": -50, "interval": 100 },
      { "address": "0A:0B:0C:0D:0E:0F", "rssi": -60, "from": 0.3, "interval": 100 },
      { "address": "0A:0B:0C:0D:0E:10", "rssi": -90, "interval": 100 }
    ]
  })";
  long h = openDriver(config);
  CHECK(h != 0, "open");
  if (!h) {
    return;
  }
  std::vector<Event> v = collect(h, 1.5);
  CHECK(v.size() == 2, "two devices; the weak one is ignored");
  if (v.size() == 2) {
    CHECK(v[0].vclass == 1040 && v[0].data == std::vector<uint8_t>({ 0xCE, 1, 'W', 'a', 't', 'c', 'h' }),
          "own template: rssi, present, name");
    const uint8_t g[16] = { 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xF5, 0x05, 0x00, 1, 2, 3, 4, 5, 6 };
    CHECK(0 == memcmp(v[0].guid, g, 16), "GUID with the address");
    CHECK(v[1].data[0] == 0xC4 && v[1].data[1] == 2, "second device, two present");
  }
  pClose(h);
}

static void
testBadConfig(void)
{
  printf("Configuration errors\n");
  CHECK(0 == openDriver(R"({"devices":[{"zone":1}]})"), "device without address or name refused");
  CHECK(0 == openDriver(R"({"defaults":{"detect-events":[{"class":20,"type":49,"data":["{{nope}}"]}]}})"),
        "unknown token refused");
  CHECK(0 == openDriver("not json"), "not JSON refused");
}

int
main(int argc, char **argv)
{
  if (argc < 2) {
    fprintf(stderr, "Usage: %s <driver>\n", argv[0]);
    return 2;
  }

  void *lib = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
  if (!lib) {
    fprintf(stderr, "dlopen: %s\n", dlerror());
    return 1;
  }
  pOpen  = reinterpret_cast<fnOpen>(dlsym(lib, "VSCPOpen"));
  pClose = reinterpret_cast<fnClose>(dlsym(lib, "VSCPClose"));
  pWrite = reinterpret_cast<fnWrite>(dlsym(lib, "VSCPWrite"));
  pRead  = reinterpret_cast<fnRead>(dlsym(lib, "VSCPRead"));
  if (!pOpen || !pClose || !pWrite || !pRead) {
    fprintf(stderr, "The driver API is not complete\n");
    return 1;
  }

  testArrival();
  testWatched();
  testReportAll();
  testBadConfig();

  printf("%s: %d failure(s)\n", g_failures ? "FAILED" : "PASSED", g_failures);
  return g_failures ? 1 : 0;
}
