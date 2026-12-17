// scanner-sim.cpp
//
// A scanner that plays the advertisements of the "simulate" list of the
// configuration. For tests, and to try event configurations without
// Bluetooth devices.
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

#include "scanner.h"

#include <chrono>
#include <thread>
#include <vector>

namespace bt {

namespace {

struct Source {
  Advert adv;
  double from     = 0;    // s
  double to       = 1e12; // s
  int64_t interval = 1000; // ms
  int64_t next     = 0;    // ms
};

class SimulatedScanner : public Scanner {
public:
  explicit SimulatedScanner(const nlohmann::json &list)
  {
    if (!list.is_array()) {
      return;
    }
    for (const auto &j : list) {
      Source s;
      s.adv.address  = j.value("address", std::string());
      s.adv.name     = j.value("name", std::string());
      s.adv.rssi     = j.value("rssi", -60);
      s.adv.bTxPower = j.contains("txpower");
      s.adv.txPower  = j.value("txpower", 0);
      s.from         = j.value("from", 0.0);
      s.to           = j.value("to", 1e12);
      s.interval     = (std::max)(static_cast<int64_t>(10), j.value("interval", static_cast<int64_t>(1000)));
      s.next         = static_cast<int64_t>(s.from * 1000);
      m_sources.push_back(s);
    }
  }

  std::string name(void) const override { return "simulated"; }

  bool run(const Callback &cb, const std::atomic<bool> &quit, std::string &err) override
  {
    (void) err;
    const auto start = std::chrono::steady_clock::now();
    while (!quit) {
      const int64_t now =
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count();
      for (auto &s : m_sources) {
        if (now >= s.next && now <= static_cast<int64_t>(s.to * 1000)) {
          cb(s.adv);
          s.next = now + s.interval;
        }
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return true;
  }

private:
  std::vector<Source> m_sources;
};

} // namespace

std::unique_ptr<Scanner>
makeSimulatedScanner(const nlohmann::json &list)
{
  return std::unique_ptr<Scanner>(new SimulatedScanner(list));
}

} // namespace bt
