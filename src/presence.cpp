// presence.cpp
//
// Bluetooth LE presence: matching, timeouts and event data. See presence.h.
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

#ifdef WIN32
#include <pch.h>
#endif

#include "presence.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>

using json = nlohmann::json;

namespace bt {

// CLASS1.INFORMATION (20), Token activity (37), Detect (49)
static const uint16_t CLASS_INFORMATION = 20;
static const uint16_t TYPE_TOKEN        = 37;
static const uint16_t TYPE_DETECT       = 49;

///////////////////////////////////////////////////////////////////////////////
// Defaults
//

std::vector<EventSpec>
defaultDetectEvents(void)
{
  return {
    { CLASS_INFORMATION,
      TYPE_TOKEN,
      { "{{token-code}}", "{{zone}}", "{{subzone}}", "0", "{{address[0]}}", "{{address[1]}}", "{{address[2]}}",
        "{{address[3]}}" } },
    { CLASS_INFORMATION,
      TYPE_TOKEN,
      { "{{token-code}}", "{{zone}}", "{{subzone}}", "1", "{{address[4]}}", "{{address[5]}}" } },
    { CLASS_INFORMATION, TYPE_DETECT, { "{{index}}", "{{zone}}", "{{subzone}}" } },
  };
}

std::vector<EventSpec>
defaultLeaveEvents(void)
{
  std::vector<EventSpec> v = defaultDetectEvents();
  v.pop_back(); // Token activity only
  return v;
}

///////////////////////////////////////////////////////////////////////////////
// Addresses and names
//

static std::string
upper(std::string s)
{
  std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
  return s;
}

static int
hexValue(char c)
{
  if (c >= '0' && c <= '9') {
    return c - '0';
  }
  c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
  if (c >= 'A' && c <= 'F') {
    return c - 'A' + 10;
  }
  return -1;
}

std::string
normalizeAddress(const std::string &address)
{
  std::string hex;
  for (char c : address) {
    if (hexValue(c) >= 0) {
      hex += static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    }
    else if (c != ':' && c != '-' && c != '_' && c != ' ') {
      return upper(address); // Not an address: as it is
    }
  }
  if (hex.length() != 12) {
    return upper(address); // A UUID (macOS) or something else
  }
  std::string out;
  for (size_t i = 0; i < 12; i += 2) {
    if (i) {
      out += ':';
    }
    out += hex.substr(i, 2);
  }
  return out;
}

bool
addressBytes(const std::string &address, uint8_t bytes[6])
{
  std::string hex;
  for (char c : address) {
    if (hexValue(c) >= 0) {
      hex += c;
    }
    else if (c != ':' && c != '-' && c != '_') {
      return false;
    }
  }
  if (hex.length() < 12) {
    return false;
  }
  hex = hex.substr(hex.length() - 12); // A UUID: its last six bytes
  for (int i = 0; i < 6; i++) {
    bytes[i] = static_cast<uint8_t>(hexValue(hex[2 * i]) * 16 + hexValue(hex[2 * i + 1]));
  }
  return true;
}

bool
globMatch(const std::string &pattern, const std::string &text)
{
  size_t p = 0, t = 0, star = std::string::npos, mark = 0;
  while (t < text.length()) {
    if (p < pattern.length() &&
        (pattern[p] == '?' ||
         std::toupper(static_cast<unsigned char>(pattern[p])) == std::toupper(static_cast<unsigned char>(text[t])))) {
      p++;
      t++;
    }
    else if (p < pattern.length() && pattern[p] == '*') {
      star = p++;
      mark = t;
    }
    else if (star != std::string::npos) {
      p = star + 1;
      t = ++mark;
    }
    else {
      return false;
    }
  }
  while (p < pattern.length() && pattern[p] == '*') {
    p++;
  }
  return p == pattern.length();
}

///////////////////////////////////////////////////////////////////////////////
// Event data
//

// The bytes of one data item
static bool
itemBytes(const std::string &item, const Context *pctx, std::vector<uint8_t> &out, std::string &err)
{
  std::string s = item;
  s.erase(0, s.find_first_not_of(" \t"));
  s.erase(s.find_last_not_of(" \t") + 1);

  if (s.size() < 4 || s.compare(0, 2, "{{") != 0 || s.compare(s.size() - 2, 2, "}}") != 0) {
    // A number
    char *end = nullptr;
    long v    = strtol(s.c_str(), &end, 0);
    if (s.empty() || *end != '\0' || v < -128 || v > 255) {
      err = "\"" + item + "\" is not a byte (0-255) or a {{token}}";
      return false;
    }
    out.push_back(static_cast<uint8_t>(v & 0xff));
    return true;
  }

  std::string token = s.substr(2, s.size() - 4);
  token.erase(0, token.find_first_not_of(' '));
  token.erase(token.find_last_not_of(' ') + 1);

  // Values to check templates with
  Context dummy;
  Device dev;
  if (nullptr == pctx) {
    dummy.pdev        = &dev;
    dummy.adv.address = "00:00:00:00:00:00";
    pctx              = &dummy;
  }
  const Device &d = *pctx->pdev;
  const int code  = pctx->bArrive ? 1 : 2; // Token activity: touched, released

  uint8_t addr[6] = { 0 };
  addressBytes(pctx->adv.address, addr);

  if (token == "index") {
    out.push_back(d.index);
  }
  else if (token == "zone") {
    out.push_back(d.zone);
  }
  else if (token == "subzone") {
    out.push_back(d.subzone);
  }
  else if (token == "event-code") {
    out.push_back(static_cast<uint8_t>(code));
  }
  else if (token == "token-code") {
    out.push_back(static_cast<uint8_t>((18 << 2) | code)); // Bluetooth device, 48 bits
  }
  else if (token == "rssi") {
    out.push_back(static_cast<uint8_t>(pctx->adv.rssi & 0xff));
  }
  else if (token == "txpower") {
    out.push_back(static_cast<uint8_t>((pctx->adv.bTxPower ? pctx->adv.txPower : 0) & 0xff));
  }
  else if (token == "present") {
    out.push_back(static_cast<uint8_t>((std::min)(pctx->nPresent, static_cast<size_t>(255))));
  }
  else if (token == "address") {
    out.insert(out.end(), addr, addr + 6);
  }
  else if (token == "name") {
    out.insert(out.end(), pctx->adv.name.begin(), pctx->adv.name.end());
  }
  else if (token.compare(0, 8, "address[") == 0 && token.size() == 10 && token[9] == ']' && token[8] >= '0' &&
           token[8] <= '5') {
    out.push_back(addr[token[8] - '0']);
  }
  else {
    err = "unknown token {{" + token +
          "}} (index, zone, subzone, event-code, token-code, rssi, txpower, present, address, address[0]-address[5], "
          "name)";
    return false;
  }
  return true;
}

static bool
build(const EventSpec &spec, const Context *pctx, std::vector<uint8_t> &data, std::string &err)
{
  data.clear();
  for (const auto &item : spec.data) {
    if (!itemBytes(item, pctx, data, err)) {
      return false;
    }
  }
  // Level I classes carry at most 8 bytes, Level II 512. Only {{name}} can
  // make the data longer than checkSpec allowed: it is cut.
  const size_t max = (spec.vscpClass < 512) ? 8 : 512;
  if (data.size() > max) {
    data.resize(max);
  }
  return true;
}

bool
buildData(const EventSpec &spec, const Context &ctx, std::vector<uint8_t> &data, std::string &err)
{
  return build(spec, &ctx, data, err);
}

bool
checkSpec(const EventSpec &spec, std::string &err)
{
  std::vector<uint8_t> data;
  if (!build(spec, nullptr, data, err)) {
    return false;
  }
  // Count the fixed size: a template that is too long for a Level I event is
  // an error, except for {{name}}, which is cut
  size_t fixed = 0;
  for (const auto &item : spec.data) {
    std::vector<uint8_t> one;
    std::string e;
    if (item.find("{{name}}") != std::string::npos) {
      continue;
    }
    itemBytes(item, nullptr, one, e);
    fixed += one.size();
  }
  if (spec.vscpClass < 512 && fixed > 8) {
    err = "class " + std::to_string(spec.vscpClass) + " is a Level I class: at most 8 data bytes, not " +
          std::to_string(fixed);
    return false;
  }
  if (fixed > 512) {
    err = "at most 512 data bytes";
    return false;
  }
  return true;
}

///////////////////////////////////////////////////////////////////////////////
// Configuration
//

static bool
parseEvents(const json &j, std::vector<EventSpec> &events, const std::string &where, std::string &err)
{
  if (!j.is_array()) {
    err = where + ": must be a list of events";
    return false;
  }
  events.clear();
  for (const auto &je : j) {
    if (!je.is_object() || !je.contains("class") || !je.contains("type")) {
      err = where + ": every event needs \"class\" and \"type\"";
      return false;
    }
    EventSpec spec;
    int vclass = je["class"].get<int>();
    int vtype  = je["type"].get<int>();
    if (vclass < 0 || vclass > 0xffff || vtype < 0 || vtype > 0xffff) {
      err = where + ": class and type are 0-65535";
      return false;
    }
    spec.vscpClass = static_cast<uint16_t>(vclass);
    spec.vscpType  = static_cast<uint16_t>(vtype);
    if (je.contains("data")) {
      if (!je["data"].is_array()) {
        err = where + ": \"data\" must be a list";
        return false;
      }
      for (const auto &item : je["data"]) {
        if (item.is_number_integer()) {
          spec.data.push_back(std::to_string(item.get<int>()));
        }
        else if (item.is_string()) {
          spec.data.push_back(item.get<std::string>());
        }
        else {
          err = where + ": data items are numbers or strings";
          return false;
        }
      }
    }
    std::string e;
    if (!checkSpec(spec, e)) {
      err = where + ": " + e;
      return false;
    }
    events.push_back(spec);
  }
  return true;
}

static bool
parseDevice(const json &j, const Device &base, Device &dev, const std::string &where, std::string &err)
{
  dev        = base;
  dev.label   = "";
  dev.address = "";
  dev.name    = "";
  if (!j.is_object()) {
    err = where + ": must be an object";
    return false;
  }
  try {
    dev.label   = j.value("label", std::string());
    dev.address = normalizeAddress(j.value("address", std::string()));
    dev.name    = j.value("name", std::string());
    int index   = j.value("index", static_cast<int>(base.index));
    int zone    = j.value("zone", static_cast<int>(base.zone));
    int subzone = j.value("subzone", static_cast<int>(base.subzone));
    if (index < 0 || index > 255 || zone < 0 || zone > 255 || subzone < 0 || subzone > 255) {
      err = where + ": index, zone and subzone are 0-255";
      return false;
    }
    dev.index        = static_cast<uint8_t>(index);
    dev.zone         = static_cast<uint8_t>(zone);
    dev.subzone      = static_cast<uint8_t>(subzone);
    dev.rssiMin      = j.value("rssi-min", base.rssiMin);
    dev.timeout      = j.value("timeout", base.timeout);
    dev.bAddressGuid = j.value("guid-from-address", base.bAddressGuid);
    if (dev.timeout < 1) {
      err = where + ": timeout must be at least 1 second";
      return false;
    }
    if (j.contains("detect-events") && !parseEvents(j["detect-events"], dev.detect, where + " detect-events", err)) {
      return false;
    }
    if (j.contains("leave-events") && !parseEvents(j["leave-events"], dev.leave, where + " leave-events", err)) {
      return false;
    }
  }
  catch (const std::exception &ex) {
    err = where + ": " + ex.what();
    return false;
  }
  return true;
}

bool
parseConfig(const json &j, Config &cfg, std::string &err)
{
  cfg                 = Config();
  cfg.defaults.detect = defaultDetectEvents();
  cfg.defaults.leave  = defaultLeaveEvents();

  try {
    cfg.bReportAll = j.value("report-all", false);
  }
  catch (const std::exception &ex) {
    err = std::string("report-all: ") + ex.what();
    return false;
  }

  if (j.contains("defaults")) {
    Device d;
    if (!parseDevice(j["defaults"], cfg.defaults, d, "defaults", err)) {
      return false;
    }
    cfg.defaults = d;
  }

  if (j.contains("devices")) {
    if (!j["devices"].is_array()) {
      err = "devices: must be a list";
      return false;
    }
    int n = 0;
    for (const auto &jd : j["devices"]) {
      Device d;
      const std::string where = "devices[" + std::to_string(n++) + "]";
      if (!parseDevice(jd, cfg.defaults, d, where, err)) {
        return false;
      }
      if (d.address.empty() && d.name.empty()) {
        err = where + ": needs \"address\" or \"name\"";
        return false;
      }
      if (d.label.empty()) {
        d.label = d.address.empty() ? d.name : d.address;
      }
      cfg.devices.push_back(d);
    }
  }
  return true;
}

///////////////////////////////////////////////////////////////////////////////
// Tracker
//

Tracker::Tracker(const Config &cfg)
  : m_cfg(cfg)
  , m_lastSeen(cfg.devices.size(), -1)
  , m_lastRssi(cfg.devices.size(), 0)
{
}

Tracker::DeviceState
Tracker::deviceState(size_t n) const
{
  DeviceState st;
  if (n < m_cfg.devices.size()) {
    st.bPresent = (m_present.find("#" + std::to_string(n)) != m_present.end());
    st.lastSeen = m_lastSeen[n];
    st.rssi     = m_lastRssi[n];
  }
  return st;
}

const Device *
Tracker::match(const std::string &address, const std::string &name) const
{
  for (const auto &d : m_cfg.devices) {
    if (!d.address.empty()) {
      if (d.address == address) {
        return &d;
      }
    }
    else if (!name.empty() && globMatch(d.name, name)) {
      return &d;
    }
  }
  return m_cfg.bReportAll ? &m_cfg.defaults : nullptr;
}

std::vector<Tracker::Change>
Tracker::onAdvert(const Advert &advIn, int64_t now)
{
  std::vector<Change> changes;

  Advert adv   = advIn;
  adv.address  = normalizeAddress(adv.address);

  // Names come in some advertisements (or scan responses) only
  if (!adv.name.empty()) {
    if (m_names.size() > 4096) {
      m_names.clear(); // Random addresses: do not grow for ever
    }
    m_names[adv.address] = adv.name;
  }
  else {
    auto it = m_names.find(adv.address);
    if (it != m_names.end()) {
      adv.name = it->second;
    }
  }

  const Device *pdev = match(adv.address, adv.name);
  if (nullptr == pdev || adv.rssi < pdev->rssiMin) {
    return changes;
  }

  std::string key;
  if (pdev == &m_cfg.defaults) {
    key = "@" + adv.address;
  }
  else {
    const size_t n = static_cast<size_t>(pdev - m_cfg.devices.data());
    key            = "#" + std::to_string(n);
    m_lastSeen[n]  = now;
    m_lastRssi[n]  = adv.rssi;
  }

  auto it = m_present.find(key);
  if (it == m_present.end()) {
    Present p;
    p.pdev       = pdev;
    p.adv        = adv;
    p.firstSeen  = now;
    p.lastSeen   = now;
    m_present[key] = p;

    Change c;
    c.bArrive  = true;
    c.pdev     = pdev;
    c.adv      = adv;
    c.nPresent = m_present.size();
    changes.push_back(c);
  }
  else {
    it->second.adv      = adv;
    it->second.lastSeen = now;
  }
  return changes;
}

std::vector<Tracker::Change>
Tracker::tick(int64_t now)
{
  std::vector<Change> changes;
  for (auto it = m_present.begin(); it != m_present.end();) {
    if (now - it->second.lastSeen >= static_cast<int64_t>(it->second.pdev->timeout) * 1000) {
      Change c;
      c.bArrive = false;
      c.pdev    = it->second.pdev;
      c.adv     = it->second.adv;
      it        = m_present.erase(it);
      c.nPresent = m_present.size();
      changes.push_back(c);
    }
    else {
      ++it;
    }
  }
  return changes;
}

std::vector<Tracker::Present>
Tracker::present(void) const
{
  std::vector<Present> v;
  for (const auto &kv : m_present) {
    v.push_back(kv.second);
  }
  return v;
}

} // namespace bt
