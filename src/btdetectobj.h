// btdetectobj.h
//
// The driver object: scans for Bluetooth LE devices and sends events when
// a watched device comes and when it leaves.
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

#ifndef VSCPL2DRV_BTDETECT_BTDETECTOBJ_H
#define VSCPL2DRV_BTDETECT_BTDETECTOBJ_H

#include <atomic>
#include <condition_variable>
#include <deque>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include <guid.h>
#include <vscp.h>

#include <nlohmann/json.hpp>

#include "presence.h"
#include "scanner.h"

class CBtDetectObj {
public:
  CBtDetectObj();
  ~CBtDetectObj();

  /*!
      Read the configuration and start scanning.
      @param path Path to the JSON configuration file, or the JSON itself
      @param pguid The 16 byte GUID the daemon gave the driver
      @return VSCP_ERROR_SUCCESS or an error code
  */
  int open(const std::string &path, const uint8_t *pguid);

  /// Stop
  void close(void);

  /*!
      An event from the daemon. Register reads and writes addressed to the
      driver are answered; other events are ignored.
      @return true
  */
  bool addEvent2SendQueue(const vscpEvent *pEvent);

  /*!
      Wait for an event for the daemon.
      @return CANAL_ERROR_SUCCESS, CANAL_ERROR_FIFO_EMPTY or CANAL_ERROR_TIMEOUT
  */
  int readEvent(vscpEvent *pEvent, unsigned long timeout);

  /// Read the configuration (a file path or a JSON string)
  int doLoadConfig(const std::string &path);

  /// Read a Level II register (32-bit address)
  uint8_t readRegister(uint32_t reg);

  /// Write a Level II register. Returns the value it has after the write
  uint8_t writeRegister(uint32_t reg, uint8_t value);

private:
  void setupLogging(const nlohmann::json &j);
  void scanThread(void);
  void tickThread(void);
  void onAdvert(const bt::Advert &adv);
  void sendChanges(const std::vector<bt::Tracker::Change> &changes);
  void queueEvent(uint16_t vscpClass, uint16_t vscpType, const std::vector<uint8_t> &data, const uint8_t *guid = nullptr);
  void handleLevel1Protocol(uint16_t vscpType, const uint8_t *pdata, uint16_t size);
  void handleLevel2Protocol(uint16_t vscpType, const uint8_t *pdata, uint16_t size);
  uint8_t readLevel1Register(uint16_t page, uint8_t offset);
  uint8_t writeLevel1Register(uint16_t page, uint8_t offset, uint8_t value);
  int64_t now(void) const; // ms, monotonic

public:
  // Configuration
  std::string m_path;
  cguid m_guid;
  nlohmann::json m_j_config;
  bt::Config m_cfg;
  nlohmann::json m_scannerCfg; // The "scanner" block
  nlohmann::json m_simulate;   // The "simulate" list (tests)
  int m_retry;                 // Seconds between scanner restarts after a failure
  bool m_bLogUnknown;          // Log devices that are not watched, once each
  uint8_t m_nickname;          // Level I node address for register access
  std::string m_mdfUrl;        // For the standard registers (max 32 characters)
  size_t m_maxInQueue;

private:
  std::atomic<bool> m_bQuit;
  std::thread m_scanner;
  std::thread m_ticker;
  std::mutex m_mutexWait;
  std::condition_variable m_cvWait;
  std::chrono::steady_clock::time_point m_start;

  std::unique_ptr<bt::Scanner> m_pScanner;
  std::atomic<bool> m_bScanning;
  std::atomic<bool> m_bScanFailed;

  std::mutex m_mutexTracker;
  std::unique_ptr<bt::Tracker> m_pTracker;
  std::set<std::string> m_logged; // Unknown devices logged
  uint64_t m_nAdverts;

  // Standard register state
  uint8_t m_userId[5];
  uint16_t m_pageSelect;

  std::deque<vscpEvent *> m_receiveQueue;
  std::mutex m_mutexReceiveQueue;
  std::condition_variable m_cvReceiveQueue;
};

#endif
