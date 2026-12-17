// scanner-corebluetooth.mm
//
// The macOS scanner: CoreBluetooth. macOS does not give the Bluetooth
// address of a device: a device is known by a UUID that this Mac gives it,
// and that UUID is its address in the configuration and the log.
//
// The program that loads the driver needs Bluetooth access (System
// Settings, Privacy & Security, Bluetooth).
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

#include "scanner.h"

#include <chrono>
#include <thread>

#import <CoreBluetooth/CoreBluetooth.h>
#import <Foundation/Foundation.h>

@interface VscpBtDelegate : NSObject <CBCentralManagerDelegate> {
@public
  const bt::Scanner::Callback *cb;
  std::atomic<int> state; // CBManagerState
  std::atomic<bool> bScanning;
}
@end

@implementation VscpBtDelegate

- (instancetype)init
{
  self = [super init];
  if (self) {
    cb        = nullptr;
    state     = CBManagerStateUnknown;
    bScanning = false;
  }
  return self;
}

- (void)centralManagerDidUpdateState:(CBCentralManager *)central
{
  state = static_cast<int>(central.state);
  if (central.state == CBManagerStatePoweredOn && !bScanning) {
    [central scanForPeripheralsWithServices:nil options:@{ CBCentralManagerScanOptionAllowDuplicatesKey : @YES }];
    bScanning = true;
  }
}

- (void)centralManager:(CBCentralManager *)central
  didDiscoverPeripheral:(CBPeripheral *)peripheral
      advertisementData:(NSDictionary<NSString *, id> *)advertisementData
                   RSSI:(NSNumber *)RSSI
{
  (void) central;
  if (nullptr == cb || RSSI.intValue == 127) { // 127: not available
    return;
  }
  bt::Advert adv;
  adv.address    = std::string(peripheral.identifier.UUIDString.UTF8String);
  NSString *name = advertisementData[CBAdvertisementDataLocalNameKey];
  if (nil == name) {
    name = peripheral.name;
  }
  if (nil != name) {
    adv.name = std::string(name.UTF8String);
  }
  adv.rssi       = RSSI.intValue;
  NSNumber *tx   = advertisementData[CBAdvertisementDataTxPowerLevelKey];
  if (nil != tx) {
    adv.bTxPower = true;
    adv.txPower  = tx.intValue;
  }
  (*cb)(adv);
}

@end

namespace bt {

namespace {

class CoreBluetoothScanner : public Scanner {
public:
  explicit CoreBluetoothScanner(const nlohmann::json &cfg) { (void) cfg; }

  std::string name(void) const override { return "CoreBluetooth"; }

  bool run(const Callback &cb, const std::atomic<bool> &quit, std::string &err) override
  {
    @autoreleasepool {
      dispatch_queue_t queue    = dispatch_queue_create("org.vscp.vscpl2drv-btdetect", DISPATCH_QUEUE_SERIAL);
      VscpBtDelegate *delegate  = [[VscpBtDelegate alloc] init];
      delegate->cb              = &cb;
      CBCentralManager *manager = [[CBCentralManager alloc] initWithDelegate:delegate queue:queue];

      bool bOk        = true;
      const auto start = std::chrono::steady_clock::now();
      while (!quit) {
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
        const int state = delegate->state;
        if (state == CBManagerStateUnsupported) {
          err = "Bluetooth LE is not supported on this Mac";
          bOk = false;
        }
        else if (state == CBManagerStateUnauthorized) {
          err = "no Bluetooth access: allow it for the daemon in System Settings, Privacy & Security, Bluetooth";
          bOk = false;
        }
        else if (state == CBManagerStatePoweredOff) {
          err = "Bluetooth is off";
          bOk = false;
        }
        else if (state == CBManagerStateUnknown && std::chrono::steady_clock::now() - start > std::chrono::seconds(30)) {
          err = "CoreBluetooth did not start";
          bOk = false;
        }
        if (!bOk) {
          break;
        }
      }

      dispatch_sync(queue, ^{
        if (delegate->bScanning) {
          [manager stopScan];
        }
        delegate->cb = nullptr;
        manager.delegate = nil;
      });
      return bOk;
    }
  }
};

} // namespace

std::unique_ptr<Scanner>
makeSystemScanner(const nlohmann::json &cfg)
{
  return std::unique_ptr<Scanner>(new CoreBluetoothScanner(cfg));
}

} // namespace bt
