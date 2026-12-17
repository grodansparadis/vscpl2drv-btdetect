// presence.h
//
// Bluetooth LE presence: which configured devices are near, when they come
// and when they leave, and the VSCP events sent for that. No Bluetooth code
// here: the scanners (scanner.h) hand over advertisements.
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

#ifndef VSCPL2DRV_BTDETECT_PRESENCE_H
#define VSCPL2DRV_BTDETECT_PRESENCE_H

#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

namespace bt {

// One received advertisement
struct Advert {
  // "AA:BB:CC:DD:EE:FF" (Linux, Windows), or the peripheral's UUID on macOS,
  // which does not give the address. Upper case.
  std::string address;
  std::string name;      // Empty when the advertisement has none
  int rssi        = 0;   // dBm
  bool bTxPower   = false;
  int txPower     = 0;   // dBm, when bTxPower
};

// An event to send: class, type and a data template. Each data item is a
// number (0-255, also "0x49") or a token such as "{{zone}}" or "{{address[2]}}".
struct EventSpec {
  uint16_t vscpClass = 0;
  uint16_t vscpType  = 0;
  std::vector<std::string> data;
};

// A device to watch, or the defaults for devices that are not listed
struct Device {
  std::string label;        // For the log
  std::string address;      // Match on address (upper case), or
  std::string name;         // match on the advertised name, * and ? allowed
  uint8_t index     = 0;
  uint8_t zone      = 0;
  uint8_t subzone   = 0;
  int rssiMin       = -127; // Weaker advertisements are ignored
  int timeout       = 60;   // Seconds without an advertisement before it has left
  bool bAddressGuid = false;  // Events get the driver GUID with the address in bytes 10-15
  std::vector<EventSpec> detect;
  std::vector<EventSpec> leave;
};

struct Config {
  bool bReportAll = false;   // Unlisted devices also give events (with the defaults)
  Device defaults;
  std::vector<Device> devices;
};

// The events sent when nothing else is configured: CLASS1.INFORMATION Token
// activity (type 18, Bluetooth, 48 bits, in two frames) and Detect when a
// device comes, Token activity "released" when it leaves.
std::vector<EventSpec> defaultDetectEvents(void);
std::vector<EventSpec> defaultLeaveEvents(void);

// Reads the "defaults", "devices" and "report-all" keys of the configuration
bool parseConfig(const nlohmann::json &j, Config &cfg, std::string &err);

// The six bytes of an address. A macOS UUID gives its last six bytes.
// False if the address can not be read.
bool addressBytes(const std::string &address, uint8_t bytes[6]);

// Upper case, and "aa-bb-.." or "aabbcc.." written as "AA:BB:.."
std::string normalizeAddress(const std::string &address);

// * matches any text, ? one character. Case is ignored.
bool globMatch(const std::string &pattern, const std::string &text);

// What the tokens of an event's data are filled in with
struct Context {
  const Device *pdev = nullptr;
  Advert adv;
  bool bArrive    = true;
  size_t nPresent = 0; // Devices present after the change
};

// The data of an event. False, with err set, if a token is unknown or the
// data does not fit the class (8 bytes for Level I classes).
bool buildData(const EventSpec &spec, const Context &ctx, std::vector<uint8_t> &data, std::string &err);

// Checks a template without an advertisement (for the configuration)
bool checkSpec(const EventSpec &spec, std::string &err);

// Keeps track of who is present
class Tracker {
public:
  struct Change {
    bool bArrive = true;
    const Device *pdev = nullptr;
    Advert adv;          // The last advertisement of the device
    size_t nPresent = 0; // Devices present after the change
  };

  struct Present {
    const Device *pdev = nullptr;
    Advert adv;
    int64_t firstSeen = 0; // ms
    int64_t lastSeen  = 0; // ms
  };

  explicit Tracker(const Config &cfg);

  // An advertisement at time now (ms). Returns an arrival if the device was
  // not present.
  std::vector<Change> onAdvert(const Advert &adv, int64_t now);

  // Leaves of devices not heard of for their timeout
  std::vector<Change> tick(int64_t now);

  // The device of an address (and name), or nullptr if it is not watched
  const Device *match(const std::string &address, const std::string &name) const;

  size_t presentCount(void) const { return m_present.size(); }
  std::vector<Present> present(void) const;

  // Listed device n (from 0): present, time it was last heard of (ms, -1
  // never) and the RSSI then
  struct DeviceState {
    bool bPresent    = false;
    int64_t lastSeen = -1;
    int rssi         = 0;
  };
  DeviceState deviceState(size_t n) const;

private:
  const Config &m_cfg;
  std::map<std::string, Present> m_present; // Key: device number or address
  std::map<std::string, std::string> m_names; // Last name of each address
  std::vector<int64_t> m_lastSeen;            // Of each listed device
  std::vector<int> m_lastRssi;
};

} // namespace bt

#endif
