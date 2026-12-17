// scanner-winrt.cpp
//
// The Windows scanner: the BluetoothLEAdvertisementWatcher of WinRT, with
// C++/WinRT (in the Windows SDK). Windows 10 version 2004 or newer.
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

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "scanner.h"

#include <chrono>
#include <cstdio>
#include <mutex>
#include <thread>

#include <winrt/Windows.Devices.Bluetooth.Advertisement.h>
#include <winrt/Windows.Devices.Bluetooth.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Foundation.h>

using namespace winrt::Windows::Devices::Bluetooth;
using namespace winrt::Windows::Devices::Bluetooth::Advertisement;

namespace bt {

namespace {

std::string
formatAddress(uint64_t a)
{
  char buf[24];
  snprintf(buf,
           sizeof(buf),
           "%02X:%02X:%02X:%02X:%02X:%02X",
           static_cast<unsigned>((a >> 40) & 0xff),
           static_cast<unsigned>((a >> 32) & 0xff),
           static_cast<unsigned>((a >> 24) & 0xff),
           static_cast<unsigned>((a >> 16) & 0xff),
           static_cast<unsigned>((a >> 8) & 0xff),
           static_cast<unsigned>(a & 0xff));
  return buf;
}

std::string
errorText(BluetoothError e)
{
  switch (e) {
    case BluetoothError::RadioNotAvailable:
      return "the Bluetooth radio is off or missing";
    case BluetoothError::ResourceInUse:
      return "the Bluetooth radio is in use";
    case BluetoothError::DeviceNotConnected:
      return "device not connected";
    case BluetoothError::DisabledByPolicy:
      return "Bluetooth is disabled by policy";
    case BluetoothError::DisabledByUser:
      return "Bluetooth access is turned off (Settings, Privacy, Radios)";
    case BluetoothError::NotSupported:
      return "Bluetooth LE scanning is not supported";
    case BluetoothError::ConsentRequired:
      return "consent is needed for Bluetooth";
    case BluetoothError::TransportNotSupported:
      return "the Bluetooth transport is not supported";
    default:
      return "Bluetooth error " + std::to_string(static_cast<int>(e));
  }
}

class WinrtScanner : public Scanner {
public:
  explicit WinrtScanner(const nlohmann::json &cfg) { m_bActive = cfg.value("active", true); }

  std::string name(void) const override { return "WinRT advertisement watcher"; }

  bool run(const Callback &cb, const std::atomic<bool> &quit, std::string &err) override
  {
    try {
      winrt::init_apartment(winrt::apartment_type::multi_threaded);
    }
    catch (...) {
      // Already initialized in this thread
    }

    try {
      BluetoothLEAdvertisementWatcher watcher;
      watcher.ScanningMode(m_bActive ? BluetoothLEScanningMode::Active : BluetoothLEScanningMode::Passive);

      std::mutex mutex;
      bool bQuitting = false;             // Under mutex: no more callbacks
      std::atomic<bool> bStopped{ false }; // The watcher stopped
      BluetoothError stopError = BluetoothError::Success;

      auto received = watcher.Received([&](BluetoothLEAdvertisementWatcher const &,
                                           BluetoothLEAdvertisementReceivedEventArgs const &args) {
        Advert adv;
        adv.address = formatAddress(args.BluetoothAddress());
        adv.name    = winrt::to_string(args.Advertisement().LocalName());
        adv.rssi    = args.RawSignalStrengthInDBm();
        auto tx     = args.TransmitPowerLevelInDBm();
        if (tx) {
          adv.bTxPower = true;
          adv.txPower  = tx.Value();
        }
        std::lock_guard<std::mutex> lock(mutex);
        if (!bQuitting) {
          cb(adv);
        }
      });

      auto stopped = watcher.Stopped(
        [&](BluetoothLEAdvertisementWatcher const &, BluetoothLEAdvertisementWatcherStoppedEventArgs const &args) {
          stopError = args.Error();
          bStopped  = true;
        });

      watcher.Start();

      while (!quit && !bStopped) {
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
      }

      {
        // After this no callback runs, and none is running
        std::lock_guard<std::mutex> lock(mutex);
        bQuitting = true;
      }
      if (!bStopped) {
        watcher.Stop();
      }
      watcher.Received(received);
      watcher.Stopped(stopped);

      if (!quit) {
        err = (stopError == BluetoothError::Success) ? std::string("the watcher stopped") : errorText(stopError);
        return false;
      }
      return true;
    }
    catch (const winrt::hresult_error &ex) {
      err = "WinRT: " + winrt::to_string(ex.message());
      return false;
    }
  }

private:
  bool m_bActive;
};

} // namespace

std::unique_ptr<Scanner>
makeSystemScanner(const nlohmann::json &cfg)
{
  return std::unique_ptr<Scanner>(new WinrtScanner(cfg));
}

} // namespace bt
