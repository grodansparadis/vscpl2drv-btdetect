// scanner.h
//
// Bluetooth LE scanners. Each platform has one, with what the platform
// gives: BlueZ over D-Bus (Linux), the WinRT advertisement watcher
// (Windows), CoreBluetooth (macOS). The simulated scanner plays the
// advertisements of the configuration, for tests.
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

#ifndef VSCPL2DRV_BTDETECT_SCANNER_H
#define VSCPL2DRV_BTDETECT_SCANNER_H

#include <atomic>
#include <functional>
#include <memory>
#include <string>

#include <nlohmann/json.hpp>

#include "presence.h"

namespace bt {

class Scanner {
public:
  using Callback = std::function<void(const Advert &)>;
  using Logger   = std::function<void(int level, const std::string &msg)>; // 0 debug, 1 info, 2 warning

  virtual ~Scanner() = default;

  // Scans, and calls cb for every advertisement, until quit is set (true) or
  // the scan fails (false, err set: no adapter, Bluetooth off, no access).
  // Called again after a failure.
  virtual bool run(const Callback &cb, const std::atomic<bool> &quit, std::string &err) = 0;

  // A name for the log, such as "BlueZ hci0"
  virtual std::string name(void) const = 0;

  void setLogger(const Logger &log) { m_log = log; }

protected:
  void log(int level, const std::string &msg) const
  {
    if (m_log) {
      m_log(level, msg);
    }
  }

private:
  Logger m_log;
};

// The scanner of the platform. cfg is the "scanner" block of the configuration.
std::unique_ptr<Scanner> makeSystemScanner(const nlohmann::json &cfg);

// Plays the "simulate" list: [{ "address", "name", "rssi", "from", "to", "interval" }],
// times in seconds from the start (interval in ms, default 1000).
std::unique_ptr<Scanner> makeSimulatedScanner(const nlohmann::json &list);

} // namespace bt

#endif
