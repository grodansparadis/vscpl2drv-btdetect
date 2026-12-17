// btdetectobj.cpp
//
// The driver object: scans for Bluetooth LE devices and sends events when a
// watched device comes and when it leaves.
//
// Register map (Level II, 32-bit addresses; Level I page p, offset o < 0x80
// is address p * 0x80 + o, offsets 0x80-0xFF are the standard registers):
//
//   0x0000       Status: bit 0 scanning, bit 1 report-all, bit 7 the
//                scanner failed (no adapter, Bluetooth off) and waits to retry
//   0x0001       Number of devices present (listed, and others with report-all)
//   0x0002       Number of listed devices
//   0x0003       Nickname (Level I register access)
//   0x0004-0x07  Advertisements received (32 bits, MSB first)
//   0x1000 + n   Listed device n (from 0): 1 present, 0 not
//   0x1100 + n   Listed device n: RSSI when it was last heard of (dBm, signed)
//   0x1200 + 4n  Listed device n: seconds since it was last heard of (32 bits,
//                MSB first, 0xFFFFFFFF never)
//   0xFFFFFF80-  Standard registers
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

#include "btdetectobj.h"
#include "version.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <fstream>

#include <canal.h>
#include <vscp-class.h>
#include <vscp-type.h>
#include <vscphelper.h>

#include <nlohmann/json.hpp>

#include <spdlog/sinks/rotating_file_sink.h>
#include <spdlog/sinks/stdout_color_sinks.h>
#include <spdlog/spdlog.h>

using json = nlohmann::json;

// Name of the driver's logger
#define DRIVER_LOGGER "vscpl2drv-btdetect"

#define MAX_DEVICES   256
#define REG_PRESENT   0x1000u
#define REG_RSSI      0x1100u
#define REG_LAST_SEEN 0x1200u

///////////////////////////////////////////////////////////////////////////////
// Helpers
//

static vscpEvent *
newEvent(void)
{
  vscpEvent *pev = new vscpEvent;
  memset(pev, 0, sizeof(vscpEvent));
  return pev;
}

static void
deleteEvent(vscpEvent *pev)
{
  if (nullptr != pev) {
    vscp_deleteEvent_v2(&pev);
  }
}

static uint8_t
byteOf(uint32_t v, int n) // n = 0 is the MSB
{
  return static_cast<uint8_t>((v >> (8 * (3 - n))) & 0xff);
}

///////////////////////////////////////////////////////////////////////////////
// CBtDetectObj
//

CBtDetectObj::CBtDetectObj()
  : m_retry(30)
  , m_bLogUnknown(true)
  , m_nickname(0)
  , m_maxInQueue(32000)
  , m_bQuit(true)
  , m_start(std::chrono::steady_clock::now())
  , m_bScanning(false)
  , m_bScanFailed(false)
  , m_nAdverts(0)
  , m_pageSelect(0)
{
  memset(m_userId, 0, sizeof(m_userId));
}

CBtDetectObj::~CBtDetectObj()
{
  close();
  for (auto pev : m_receiveQueue) {
    deleteEvent(pev);
  }
  m_receiveQueue.clear();
}

int64_t
CBtDetectObj::now(void) const
{
  return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - m_start).count();
}

///////////////////////////////////////////////////////////////////////////////
// open / close
//

int
CBtDetectObj::open(const std::string &path, const uint8_t *pguid)
{
  if (nullptr == pguid) {
    return VSCP_ERROR_PARAMETER;
  }

  m_guid.getFromArray(pguid);
  m_nickname = pguid[15];
  m_path     = path;

  int rv = doLoadConfig(path);
  if (VSCP_ERROR_SUCCESS != rv) {
    spdlog::critical("Failed to load the configuration. The driver will not start.");
    return rv;
  }

  m_pTracker.reset(new bt::Tracker(m_cfg));

  if (m_simulate.is_array() && !m_simulate.empty()) {
    m_pScanner = bt::makeSimulatedScanner(m_simulate);
  }
  else {
    m_pScanner = bt::makeSystemScanner(m_scannerCfg);
  }
  m_pScanner->setLogger([](int level, const std::string &msg) {
    if (level <= 0) {
      spdlog::debug("{}", msg);
    }
    else if (level == 1) {
      spdlog::info("{}", msg);
    }
    else {
      spdlog::warn("{}", msg);
    }
  });

  spdlog::info("vscpl2drv-btdetect {} started. GUID {}. Scanner: {}. {} device(s) watched{}.",
               VSCPL2DRV_BTDETECT_DISPLAY_VERSION,
               m_guid.getAsString(),
               m_pScanner->name(),
               m_cfg.devices.size(),
               m_cfg.bReportAll ? ", and all others (report-all)" : "");

  m_bQuit   = false;
  m_scanner = std::thread(&CBtDetectObj::scanThread, this);
  m_ticker  = std::thread(&CBtDetectObj::tickThread, this);

  return VSCP_ERROR_SUCCESS;
}

void
CBtDetectObj::close(void)
{
  if (m_bQuit && !m_scanner.joinable() && !m_ticker.joinable()) {
    return;
  }

  m_bQuit = true;
  m_cvWait.notify_all();
  m_cvReceiveQueue.notify_all();

  if (m_scanner.joinable()) {
    m_scanner.join();
  }
  if (m_ticker.joinable()) {
    m_ticker.join();
  }

  spdlog::info("vscpl2drv-btdetect stopped.");
  spdlog::default_logger()->flush();
}

///////////////////////////////////////////////////////////////////////////////
// doLoadConfig
//

int
CBtDetectObj::doLoadConfig(const std::string &pathArg)
{
  std::string path = pathArg;
  vscp_trim(path);

  if (path.empty()) {
    fprintf(stderr, "vscpl2drv-btdetect: No configuration file given.\n");
    return VSCP_ERROR_PARAMETER;
  }

  try {
    if ('{' == path.at(0)) {
      m_j_config = json::parse(path);
    }
    else {
      std::ifstream in(path, std::ifstream::in);
      if (!in.is_open()) {
        fprintf(stderr, "vscpl2drv-btdetect: Can not open configuration file %s\n", path.c_str());
        return VSCP_ERROR_PARAMETER;
      }
      in >> m_j_config;
    }
  }
  catch (const std::exception &ex) {
    fprintf(stderr, "vscpl2drv-btdetect: Configuration %s is not valid JSON: %s\n", path.c_str(), ex.what());
    return VSCP_ERROR_PARSING;
  }

  if (!m_j_config.is_object()) {
    fprintf(stderr, "vscpl2drv-btdetect: Configuration %s is not a JSON object\n", path.c_str());
    return VSCP_ERROR_PARSING;
  }

  setupLogging(m_j_config.contains("logging") ? m_j_config["logging"] : json());

  std::string err;
  if (!bt::parseConfig(m_j_config, m_cfg, err)) {
    spdlog::critical("Configuration: {}", err);
    return VSCP_ERROR_PARSING;
  }
  if (m_cfg.devices.size() > MAX_DEVICES) {
    spdlog::critical("Configuration: at most {} devices.", MAX_DEVICES);
    return VSCP_ERROR_PARSING;
  }

  try {
    m_maxInQueue  = m_j_config.value("max-in-queue", m_maxInQueue);
    m_scannerCfg  = m_j_config.contains("scanner") ? m_j_config["scanner"] : json::object();
    m_simulate    = m_j_config.contains("simulate") ? m_j_config["simulate"] : json();
    m_retry       = (std::max)(1, m_j_config.value("retry-interval", m_retry));
    m_bLogUnknown = m_j_config.value("log-unknown", m_bLogUnknown);
    m_nickname    = static_cast<uint8_t>(m_j_config.value("nickname", static_cast<int>(m_nickname)));
    m_mdfUrl      = m_j_config.value("mdf-url", std::string());
    if (m_mdfUrl.length() > 32) {
      spdlog::warn("Configuration: 'mdf-url' is longer than 32 characters and is cut.");
      m_mdfUrl.resize(32);
    }
    if (!m_scannerCfg.is_object()) {
      spdlog::critical("Configuration: 'scanner' must be an object.");
      return VSCP_ERROR_PARSING;
    }
  }
  catch (const std::exception &ex) {
    spdlog::critical("Configuration: {}", ex.what());
    return VSCP_ERROR_PARSING;
  }

  for (const auto &d : m_cfg.devices) {
    spdlog::info("Watching {}: {} {}, zone {}, subzone {}, index {}, timeout {} s{}",
                 d.label,
                 d.address.empty() ? "name" : "address",
                 d.address.empty() ? d.name : d.address,
                 d.zone,
                 d.subzone,
                 d.index,
                 d.timeout,
                 (d.rssiMin > -127) ? fmt::format(", RSSI from {} dBm", d.rssiMin) : std::string());
  }

  return VSCP_ERROR_SUCCESS;
}

///////////////////////////////////////////////////////////////////////////////
// scanThread
//
// Runs the scanner. When it fails (no adapter, Bluetooth off), it is started
// again after retry-interval seconds.
//

void
CBtDetectObj::scanThread(void)
{
  bool bReported = false;
  while (!m_bQuit) {
    std::string err;
    m_bScanning = true;
    bool bOk    = m_pScanner->run([this](const bt::Advert &adv) { onAdvert(adv); }, m_bQuit, err);
    m_bScanning = false;
    if (bOk || m_bQuit) {
      break;
    }

    m_bScanFailed = true;
    // Once as a warning, then quietly (the adapter may be off for a long time)
    if (!bReported) {
      spdlog::warn("Scanning failed: {}. Trying again every {} s.", err, m_retry);
      bReported = true;
    }
    else {
      spdlog::debug("Scanning failed: {}", err);
    }

    std::unique_lock<std::mutex> lock(m_mutexWait);
    m_cvWait.wait_for(lock, std::chrono::seconds(m_retry), [this] { return m_bQuit.load(); });
  }
}

void
CBtDetectObj::onAdvert(const bt::Advert &adv)
{
  if (m_bScanFailed) {
    m_bScanFailed = false;
    spdlog::info("Scanning with {}.", m_pScanner->name());
  }

  std::vector<bt::Tracker::Change> changes;
  {
    std::lock_guard<std::mutex> lock(m_mutexTracker);
    m_nAdverts++;
    changes = m_pTracker->onAdvert(adv, now());

    if (m_bLogUnknown) {
      const std::string address = bt::normalizeAddress(adv.address);
      if (nullptr == m_pTracker->match(address, adv.name) && m_logged.find(address) == m_logged.end()) {
        if (m_logged.size() > 4096) {
          m_logged.clear();
        }
        m_logged.insert(address);
        spdlog::info("Not watched: {}{}{}, {} dBm",
                     address,
                     adv.name.empty() ? "" : " ",
                     adv.name.empty() ? std::string() : "\"" + adv.name + "\"",
                     adv.rssi);
      }
    }
  }
  sendChanges(changes);
}

///////////////////////////////////////////////////////////////////////////////
// tickThread
//
// Devices not heard of for their timeout have left.
//

void
CBtDetectObj::tickThread(void)
{
  while (!m_bQuit) {
    std::vector<bt::Tracker::Change> changes;
    {
      std::lock_guard<std::mutex> lock(m_mutexTracker);
      changes = m_pTracker->tick(now());
    }
    sendChanges(changes);

    std::unique_lock<std::mutex> lock(m_mutexWait);
    m_cvWait.wait_for(lock, std::chrono::milliseconds(200), [this] { return m_bQuit.load(); });
  }
}

///////////////////////////////////////////////////////////////////////////////
// Events
//

void
CBtDetectObj::sendChanges(const std::vector<bt::Tracker::Change> &changes)
{
  for (const auto &c : changes) {
    const bt::Device &d = *c.pdev;
    const std::string label = (&d == &m_cfg.defaults) ? c.adv.address : d.label;
    spdlog::info("{}: {} ({}{}{}, {} dBm). {} present.",
                 c.bArrive ? "Arrived" : "Left",
                 label,
                 c.adv.address,
                 c.adv.name.empty() ? "" : " ",
                 c.adv.name.empty() ? std::string() : "\"" + c.adv.name + "\"",
                 c.adv.rssi,
                 c.nPresent);

    // The driver GUID, or with the device address in bytes 10-15
    uint8_t guid[16];
    m_guid.writeGUID(guid);
    uint8_t addr[6];
    if (d.bAddressGuid && bt::addressBytes(c.adv.address, addr)) {
      memcpy(guid + 10, addr, 6);
    }

    bt::Context ctx;
    ctx.pdev     = &d;
    ctx.adv      = c.adv;
    ctx.bArrive  = c.bArrive;
    ctx.nPresent = c.nPresent;

    for (const auto &spec : (c.bArrive ? d.detect : d.leave)) {
      std::vector<uint8_t> data;
      std::string err;
      if (!bt::buildData(spec, ctx, data, err)) {
        spdlog::error("Event {},{} for {}: {}", spec.vscpClass, spec.vscpType, label, err);
        continue;
      }
      queueEvent(spec.vscpClass, spec.vscpType, data, guid);
    }
  }
}

void
CBtDetectObj::queueEvent(uint16_t vscpClass, uint16_t vscpType, const std::vector<uint8_t> &data, const uint8_t *guid)
{
  vscpEvent *pev  = newEvent();
  pev->vscp_class = vscpClass;
  pev->vscp_type  = vscpType;
  pev->head       = VSCP_PRIORITY_NORMAL;
  pev->timestamp  = vscp_makeTimeStamp();
  vscp_setEventDateTimeBlockToNow(pev);
  if (nullptr != guid) {
    memcpy(pev->GUID, guid, 16);
  }
  else {
    m_guid.writeGUID(pev->GUID);
  }
  pev->sizeData = static_cast<uint16_t>(data.size());
  if (pev->sizeData) {
    pev->pdata = new uint8_t[pev->sizeData];
    memcpy(pev->pdata, data.data(), pev->sizeData);
  }

  {
    std::lock_guard<std::mutex> lock(m_mutexReceiveQueue);
    if (m_receiveQueue.size() >= m_maxInQueue) {
      deleteEvent(pev);
      spdlog::warn("The receive queue is full. Event dropped.");
      return;
    }
    m_receiveQueue.push_back(pev);
  }
  m_cvReceiveQueue.notify_one();
}

void
CBtDetectObj::setupLogging(const json &jlog)
{
  bool bFile                 = false;
  std::string fileLevel      = "info";
  std::string filePattern    = "[vscpl2drv-btdetect %c] [%^%l%$] %v";
  std::string filePath       = "/var/log/vscp/vscpl2drv-btdetect.log";
  size_t fileMaxSize         = 5 * 1024 * 1024;
  size_t fileMaxFiles        = 7;
  bool bConsole              = false;
  std::string consoleLevel   = "info";
  std::string consolePattern = "[vscpl2drv-btdetect %c] [%^%l%$] %v";

  if (jlog.is_object()) {
    bFile          = jlog.value("file-enable-log", bFile);
    fileLevel      = jlog.value("file-log-level", fileLevel);
    filePattern    = jlog.value("file-pattern", filePattern);
    filePath       = jlog.value("file-path", filePath);
    fileMaxSize    = jlog.value("file-max-size", fileMaxSize);
    fileMaxFiles   = jlog.value("file-max-files", fileMaxFiles);
    bConsole       = jlog.value("console-enable-log", bConsole);
    consoleLevel   = jlog.value("console-log-level", consoleLevel);
    consolePattern = jlog.value("console-pattern", consolePattern);
  }

  std::vector<spdlog::sink_ptr> sinks;

  if (bConsole) {
    auto console = std::make_shared<spdlog::sinks::stdout_color_sink_mt>();
    console->set_level(spdlog::level::from_str(consoleLevel));
    console->set_pattern(consolePattern);
    sinks.push_back(console);
  }

  if (bFile) {
    try {
      auto file = std::make_shared<spdlog::sinks::rotating_file_sink_mt>(filePath, fileMaxSize, fileMaxFiles);
      file->set_level(spdlog::level::from_str(fileLevel));
      file->set_pattern(filePattern);
      sinks.push_back(file);
    }
    catch (const spdlog::spdlog_ex &ex) {
      fprintf(stderr, "vscpl2drv-btdetect: Can not open log file %s: %s\n", filePath.c_str(), ex.what());
    }
  }

  // The driver is built so that this logger is its own and not the
  // daemon's (see cmake/driver-exports.map)
  auto logger = std::make_shared<spdlog::logger>(DRIVER_LOGGER, sinks.begin(), sinks.end());
  logger->set_level(spdlog::level::trace); // The sinks decide
  logger->flush_on(spdlog::level::info);
  spdlog::drop(DRIVER_LOGGER);
  spdlog::set_default_logger(logger);
}

///////////////////////////////////////////////////////////////////////////////
// doLoadConfig
//

int
CBtDetectObj::readEvent(vscpEvent *pEvent, unsigned long timeout)
{
  vscpEvent *pev = nullptr;
  {
    std::unique_lock<std::mutex> lock(m_mutexReceiveQueue);
    if (m_receiveQueue.empty()) {
      if (0 == timeout) {
        return CANAL_ERROR_FIFO_EMPTY;
      }
      if (!m_cvReceiveQueue.wait_for(lock, std::chrono::milliseconds(timeout), [this] {
            return m_bQuit || !m_receiveQueue.empty();
          }) ||
          m_receiveQueue.empty()) {
        return CANAL_ERROR_TIMEOUT;
      }
    }
    pev = m_receiveQueue.front();
    m_receiveQueue.pop_front();
  }

  bool bOk = vscp_copyEvent(pEvent, pev);
  deleteEvent(pev);

  return bOk ? CANAL_ERROR_SUCCESS : CANAL_ERROR_MEMORY;
}

///////////////////////////////////////////////////////////////////////////////
// addEvent2SendQueue
//
// Events from the daemon: only register access to the driver is answered.
//

bool
CBtDetectObj::addEvent2SendQueue(const vscpEvent *pEvent)
{
  if (nullptr == pEvent) {
    return false;
  }

  if (VSCP_CLASS1_PROTOCOL == pEvent->vscp_class) {
    handleLevel1Protocol(pEvent->vscp_type, pEvent->pdata, pEvent->sizeData);
  }
  else if (VSCP_CLASS2_LEVEL1_PROTOCOL == pEvent->vscp_class) {
    // The interface GUID in bytes 0-15, then the Level I data
    if (pEvent->sizeData >= 16 && nullptr != pEvent->pdata &&
        0 == memcmp(pEvent->pdata, m_guid.getGUID(), 15)) {
      handleLevel1Protocol(pEvent->vscp_type, pEvent->pdata + 16, pEvent->sizeData - 16);
    }
  }
  else if (VSCP_CLASS2_PROTOCOL == pEvent->vscp_class) {
    handleLevel2Protocol(pEvent->vscp_type, pEvent->pdata, pEvent->sizeData);
  }

  return true;
}

void
CBtDetectObj::handleLevel2Protocol(uint16_t vscpType, const uint8_t *pdata, uint16_t size)
{
  if (nullptr == pdata || size < 20 || 0 != memcmp(pdata, m_guid.getGUID(), 16)) {
    return; // Not for this driver
  }
  const uint32_t reg = (static_cast<uint32_t>(pdata[16]) << 24) | (static_cast<uint32_t>(pdata[17]) << 16) |
                       (static_cast<uint32_t>(pdata[18]) << 8) | pdata[19];

  std::vector<uint8_t> data = { byteOf(reg, 0), byteOf(reg, 1), byteOf(reg, 2), byteOf(reg, 3) };

  if (VSCP2_TYPE_PROTOCOL_READ_REGISTER == vscpType) {
    unsigned count = (size >= 22) ? ((pdata[20] << 8) | pdata[21]) : 1;
    count          = (std::min)((std::max)(count, 1u), 508u);
    for (unsigned i = 0; i < count; i++) {
      data.push_back(readRegister(reg + i));
    }
    queueEvent(VSCP_CLASS2_PROTOCOL, VSCP2_TYPE_PROTOCOL_READ_WRITE_RESPONSE, data);
  }
  else if (VSCP2_TYPE_PROTOCOL_WRITE_REGISTER == vscpType) {
    for (unsigned i = 20; i < size && data.size() < 512; i++) {
      data.push_back(writeRegister(reg + (i - 20), pdata[i]));
    }
    queueEvent(VSCP_CLASS2_PROTOCOL, VSCP2_TYPE_PROTOCOL_READ_WRITE_RESPONSE, data);
  }
}

void
CBtDetectObj::handleLevel1Protocol(uint16_t vscpType, const uint8_t *pdata, uint16_t size)
{
  if (nullptr == pdata || size < 2 || pdata[0] != m_nickname) {
    return; // Not for this driver
  }

  switch (vscpType) {
    case VSCP_TYPE_PROTOCOL_READ_REGISTER: {
      const uint8_t offset = pdata[1];
      queueEvent(VSCP_CLASS1_PROTOCOL, VSCP_TYPE_PROTOCOL_RW_RESPONSE,
                 { offset, readLevel1Register(m_pageSelect, offset) });
      break;
    }

    case VSCP_TYPE_PROTOCOL_WRITE_REGISTER: {
      if (size < 3) {
        return;
      }
      const uint8_t offset = pdata[1];
      queueEvent(VSCP_CLASS1_PROTOCOL, VSCP_TYPE_PROTOCOL_RW_RESPONSE,
                 { offset, writeLevel1Register(m_pageSelect, offset, pdata[2]) });
      break;
    }

    case VSCP_TYPE_PROTOCOL_EXTENDED_PAGE_READ: {
      // nickname, page MSB, page LSB, offset, (count, 0 = 256)
      if (size < 4) {
        return;
      }
      const uint16_t page  = static_cast<uint16_t>((pdata[1] << 8) | pdata[2]);
      const uint8_t offset = pdata[3];
      unsigned count       = (size >= 5) ? ((0 == pdata[4]) ? 256 : pdata[4]) : 1;
      if (offset + count > 256) {
        count = 256 - offset;
      }
      uint8_t seq = 0;
      for (unsigned i = 0; i < count; i += 4, seq++) {
        std::vector<uint8_t> data = { seq,
                                      static_cast<uint8_t>(page >> 8),
                                      static_cast<uint8_t>(page & 0xff),
                                      static_cast<uint8_t>(offset + i) };
        for (unsigned k = i; (k < count) && (k < i + 4); k++) {
          data.push_back(readLevel1Register(page, static_cast<uint8_t>(offset + k)));
        }
        queueEvent(VSCP_CLASS1_PROTOCOL, VSCP_TYPE_PROTOCOL_EXTENDED_PAGE_RESPONSE, data);
      }
      break;
    }

    case VSCP_TYPE_PROTOCOL_EXTENDED_PAGE_WRITE: {
      // nickname, page MSB, page LSB, offset, value(s)
      if (size < 5) {
        return;
      }
      const uint16_t page       = static_cast<uint16_t>((pdata[1] << 8) | pdata[2]);
      const uint8_t offset      = pdata[3];
      const unsigned count      = (std::min)(static_cast<unsigned>(size) - 4u, 4u);
      std::vector<uint8_t> data = { 0, static_cast<uint8_t>(page >> 8), static_cast<uint8_t>(page & 0xff), offset };
      for (unsigned i = 0; i < count; i++) {
        data.push_back(writeLevel1Register(page, static_cast<uint8_t>(offset + i), pdata[4 + i]));
      }
      queueEvent(VSCP_CLASS1_PROTOCOL, VSCP_TYPE_PROTOCOL_EXTENDED_PAGE_RESPONSE, data);
      break;
    }

    default:
      break;
  }
}

uint8_t
CBtDetectObj::readLevel1Register(uint16_t page, uint8_t offset)
{
  if (offset >= 0x80) {
    return readRegister(0xFFFFFF00u | offset);
  }
  return readRegister(static_cast<uint32_t>(page) * 0x80 + offset);
}

uint8_t
CBtDetectObj::writeLevel1Register(uint16_t page, uint8_t offset, uint8_t value)
{
  if (offset >= 0x80) {
    return writeRegister(0xFFFFFF00u | offset, value);
  }
  return writeRegister(static_cast<uint32_t>(page) * 0x80 + offset, value);
}

///////////////////////////////////////////////////////////////////////////////
// Registers
//

uint8_t
CBtDetectObj::readRegister(uint32_t reg)
{
  // Standard registers
  if (reg >= 0xFFFFFF80u) {
    const uint8_t offset = static_cast<uint8_t>(reg & 0xff);
    switch (offset) {
      case 0x80: // Alarm status
      case 0x83: // Error counter
        return 0;
      case 0x81: // VSCP specification version
        return 1;
      case 0x82:
        return 6;
      case 0x84:
      case 0x85:
      case 0x86:
      case 0x87:
      case 0x88:
        return m_userId[offset - 0x84];
      case 0x91:
        return m_nickname;
      case 0x92:
        return static_cast<uint8_t>(m_pageSelect >> 8);
      case 0x93:
        return static_cast<uint8_t>(m_pageSelect & 0xff);
      case 0x94: // Driver version
        return MAJOR_VERSION % 100;
      case 0x95:
        return MINOR_VERSION;
      case 0x96:
        return RELEASE_VERSION % 256;
      case 0x97: // Boot loader: none
        return 0xff;
      case 0x98: // Buffer size
        return 0;
      default:
        break;
    }
    if (offset >= 0xD0 && offset <= 0xDF) {
      return m_guid.getAt(offset - 0xD0);
    }
    if (offset >= 0xE0) {
      const size_t i = offset - 0xE0;
      return (i < m_mdfUrl.length()) ? static_cast<uint8_t>(m_mdfUrl[i]) : 0;
    }
    return 0;
  }

  std::lock_guard<std::mutex> lock(m_mutexTracker);

  if (reg == 0x00) {
    return static_cast<uint8_t>((m_bScanning ? 0x01 : 0) | (m_cfg.bReportAll ? 0x02 : 0) |
                                (m_bScanFailed ? 0x80 : 0));
  }
  if (reg == 0x01) {
    return static_cast<uint8_t>((std::min)(m_pTracker ? m_pTracker->presentCount() : 0, static_cast<size_t>(255)));
  }
  if (reg == 0x02) {
    return static_cast<uint8_t>((std::min)(m_cfg.devices.size(), static_cast<size_t>(255)));
  }
  if (reg == 0x03) {
    return m_nickname;
  }
  if (reg >= 0x04 && reg <= 0x07) {
    return byteOf(static_cast<uint32_t>(m_nAdverts), static_cast<int>(reg - 0x04));
  }

  // Listed devices: present, RSSI, seconds since last heard of
  if (reg >= REG_PRESENT && reg < REG_LAST_SEEN + 4 * MAX_DEVICES) {
    size_t n;
    if (reg < REG_RSSI) {
      n = reg - REG_PRESENT;
    }
    else if (reg < REG_LAST_SEEN) {
      n = reg - REG_RSSI;
    }
    else {
      n = (reg - REG_LAST_SEEN) / 4;
    }
    if (n >= m_cfg.devices.size() || !m_pTracker) {
      return (reg >= REG_LAST_SEEN) ? 0xff : 0;
    }
    const bt::Tracker::DeviceState st = m_pTracker->deviceState(n);
    if (reg < REG_RSSI) {
      return st.bPresent ? 1 : 0;
    }
    if (reg < REG_LAST_SEEN) {
      return (st.lastSeen < 0) ? 0 : static_cast<uint8_t>(st.rssi & 0xff);
    }
    const uint32_t ago = (st.lastSeen < 0) ? 0xFFFFFFFFu : static_cast<uint32_t>((now() - st.lastSeen) / 1000);
    return byteOf(ago, static_cast<int>((reg - REG_LAST_SEEN) % 4));
  }

  return 0;
}

uint8_t
CBtDetectObj::writeRegister(uint32_t reg, uint8_t value)
{
  if (reg >= 0xFFFFFF80u) {
    const uint8_t offset = static_cast<uint8_t>(reg & 0xff);
    if (offset >= 0x84 && offset <= 0x88) {
      m_userId[offset - 0x84] = value;
    }
    else if (offset == 0x92) {
      m_pageSelect = static_cast<uint16_t>((value << 8) | (m_pageSelect & 0xff));
    }
    else if (offset == 0x93) {
      m_pageSelect = static_cast<uint16_t>((m_pageSelect & 0xff00) | value);
    }
  }
  // All other registers are read only
  return readRegister(reg);
}
