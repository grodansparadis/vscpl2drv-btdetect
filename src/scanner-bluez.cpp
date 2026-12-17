// scanner-bluez.cpp
//
// The Linux scanner: BlueZ over D-Bus (sd-bus of libsystemd).
//
// It sets a discovery filter for LE with duplicate data, starts discovery
// and listens for the RSSI of devices (InterfacesAdded, PropertiesChanged).
// BlueZ only signals an RSSI that changed by 8 dB or more, so a device that
// lies still could be quiet for a long time. Discovery is therefore stopped
// and started again every "cycle" seconds: BlueZ forgets the RSSI when
// discovery stops, so every device near is heard again in the next cycle.
//
// The user the daemon runs as must be allowed to talk to BlueZ: root, or
// a member of the group bluetooth.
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
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>

#include <systemd/sd-bus.h>

namespace bt {

namespace {

const char *BLUEZ          = "org.bluez";
const char *IFACE_ADAPTER  = "org.bluez.Adapter1";
const char *IFACE_DEVICE   = "org.bluez.Device1";
const char *IFACE_OBJMGR   = "org.freedesktop.DBus.ObjectManager";

std::string
busError(const sd_bus_error *e, int r)
{
  if (e && sd_bus_error_is_set(e)) {
    return std::string(e->name ? e->name : "") + ": " + (e->message ? e->message : "");
  }
  return strerror(-r);
}

// The properties of org.bluez.Device1 the scanner uses
struct DeviceProps {
  std::string address;
  std::string name;
  bool bRssi    = false;
  int rssi      = 0;
  bool bTxPower = false;
  int txPower   = 0;
  bool bData    = false; // Service or manufacturer data: an advertisement too
};

// Reads an a{sv} of Device1 properties. The message is at the array.
int
readProps(sd_bus_message *m, DeviceProps &p)
{
  int r = sd_bus_message_enter_container(m, 'a', "{sv}");
  if (r < 0) {
    return r;
  }
  while ((r = sd_bus_message_enter_container(m, 'e', "sv")) > 0) {
    const char *key = nullptr;
    if ((r = sd_bus_message_read(m, "s", &key)) < 0) {
      return r;
    }
    const char *contents = nullptr;
    char type            = 0;
    if ((r = sd_bus_message_peek_type(m, &type, &contents)) < 0) {
      return r;
    }
    if (0 == strcmp(key, "RSSI") && contents && 0 == strcmp(contents, "n")) {
      int16_t v = 0;
      if ((r = sd_bus_message_read(m, "v", "n", &v)) < 0) {
        return r;
      }
      p.bRssi = true;
      p.rssi  = v;
    }
    else if (0 == strcmp(key, "TxPower") && contents && 0 == strcmp(contents, "n")) {
      int16_t v = 0;
      if ((r = sd_bus_message_read(m, "v", "n", &v)) < 0) {
        return r;
      }
      p.bTxPower = true;
      p.txPower  = v;
    }
    else if ((0 == strcmp(key, "Name") || 0 == strcmp(key, "Address")) && contents && 0 == strcmp(contents, "s")) {
      const char *v = nullptr;
      if ((r = sd_bus_message_read(m, "v", "s", &v)) < 0) {
        return r;
      }
      (key[0] == 'N' ? p.name : p.address) = v ? v : "";
    }
    else {
      if (0 == strcmp(key, "ServiceData") || 0 == strcmp(key, "ManufacturerData")) {
        p.bData = true;
      }
      if ((r = sd_bus_message_skip(m, "v")) < 0) {
        return r;
      }
    }
    if ((r = sd_bus_message_exit_container(m)) < 0) {
      return r;
    }
  }
  if (r < 0) {
    return r;
  }
  return sd_bus_message_exit_container(m);
}

// /org/bluez/hci0/dev_AA_BB_CC_DD_EE_FF -> AA:BB:CC:DD:EE:FF
std::string
addressOfPath(const std::string &path)
{
  size_t pos = path.rfind("/dev_");
  if (pos == std::string::npos) {
    return std::string();
  }
  std::string a = path.substr(pos + 5);
  if (a.length() != 17) {
    return std::string();
  }
  for (auto &c : a) {
    if (c == '_') {
      c = ':';
    }
  }
  return a;
}

class BluezScanner : public Scanner {
public:
  explicit BluezScanner(const nlohmann::json &cfg)
  {
    m_adapter = cfg.value("adapter", std::string("hci0"));
    m_cycle   = (std::max)(2, cfg.value("cycle", 10));
    m_bPowerOn = cfg.value("power-on", false);
    m_path    = "/org/bluez/" + m_adapter;
  }

  std::string name(void) const override { return "BlueZ " + m_adapter; }

  bool run(const Callback &cb, const std::atomic<bool> &quit, std::string &err) override
  {
    m_cb = &cb;
    m_names.clear();
    m_rssi.clear();

    sd_bus *bus = nullptr;
    int r       = sd_bus_open_system(&bus);
    if (r < 0) {
      err = std::string("can not connect to the system D-Bus: ") + strerror(-r);
      return false;
    }

    bool bOk = scan(bus, quit, err);

    // Leave discovery off (it is shared with other BlueZ clients, who keep
    // theirs)
    if (m_bDiscovering) {
      sd_bus_call_method(bus, BLUEZ, m_path.c_str(), IFACE_ADAPTER, "StopDiscovery", nullptr, nullptr, "");
      m_bDiscovering = false;
    }
    sd_bus_flush_close_unref(bus);
    m_cb = nullptr;
    return bOk;
  }

private:
  bool scan(sd_bus *bus, const std::atomic<bool> &quit, std::string &err)
  {
    sd_bus_error e = SD_BUS_ERROR_NULL;
    int r;

    // The adapter, and is it on?
    int powered = 0;
    r = sd_bus_get_property_trivial(bus, BLUEZ, m_path.c_str(), IFACE_ADAPTER, "Powered", &e, 'b', &powered);
    if (r < 0) {
      err = "no Bluetooth adapter " + m_adapter + " (" + busError(&e, r) + ")";
      sd_bus_error_free(&e);
      return false;
    }
    if (!powered) {
      if (!m_bPowerOn) {
        err = "Bluetooth adapter " + m_adapter + " is off (\"power-on\": true turns it on)";
        return false;
      }
      r = sd_bus_set_property(bus, BLUEZ, m_path.c_str(), IFACE_ADAPTER, "Powered", &e, "b", 1);
      if (r < 0) {
        err = "can not turn on Bluetooth adapter " + m_adapter + ": " + busError(&e, r);
        sd_bus_error_free(&e);
        return false;
      }
      log(1, "Turned on Bluetooth adapter " + m_adapter);
    }

    // An adapter without LE (old Bluetooth 2.x and 3.x dongles) can not hear
    // advertisements. BlueZ 5.48 and newer tell with the LE roles.
    char **roles = nullptr;
    r = sd_bus_get_property_strv(bus, BLUEZ, m_path.c_str(), IFACE_ADAPTER, "Roles", &e, &roles);
    sd_bus_error_free(&e);
    if (r >= 0) {
      bool bCentral = false;
      for (char **p = roles; p && *p; p++) {
        if (0 == strcmp(*p, "central")) {
          bCentral = true;
        }
        free(*p);
      }
      free(roles);
      if (!bCentral) {
        err = "Bluetooth adapter " + m_adapter + " has no Bluetooth LE (it can not scan for LE devices)";
        return false;
      }
    }

    // Signals: new devices (with their properties) and changed properties
    sd_bus_slot *slotAdded = nullptr, *slotChanged = nullptr;
    r = sd_bus_match_signal(bus, &slotAdded, BLUEZ, "/", IFACE_OBJMGR, "InterfacesAdded", onInterfacesAdded, this);
    if (r >= 0) {
      // Path and interface are checked in the callbacks
      r = sd_bus_match_signal(bus,
                              &slotChanged,
                              BLUEZ,
                              nullptr,
                              "org.freedesktop.DBus.Properties",
                              "PropertiesChanged",
                              onPropertiesChanged,
                              this);
    }
    if (r < 0) {
      err = std::string("can not listen for BlueZ signals: ") + strerror(-r);
      sd_bus_slot_unref(slotAdded);
      return false;
    }

    // The names BlueZ knows already
    loadNames(bus);

    // LE only, every advertisement
    sd_bus_message *m = nullptr;
    r = sd_bus_message_new_method_call(bus, &m, BLUEZ, m_path.c_str(), IFACE_ADAPTER, "SetDiscoveryFilter");
    if (r >= 0) {
      r = sd_bus_message_append(m, "a{sv}", 2, "Transport", "s", "le", "DuplicateData", "b", 1);
    }
    if (r >= 0) {
      r = sd_bus_call(bus, m, 0, &e, nullptr);
    }
    sd_bus_message_unref(m);
    if (r < 0) {
      log(2, "SetDiscoveryFilter failed: " + busError(&e, r) + ". Scanning without it.");
      sd_bus_error_free(&e);
    }

    bool bOk = true;
    auto lastStart = std::chrono::steady_clock::now() - std::chrono::hours(1);
    while (!quit) {
      // A new discovery cycle
      if (std::chrono::steady_clock::now() - lastStart >= std::chrono::seconds(m_cycle)) {
        if (m_bDiscovering) {
          sd_bus_call_method(bus, BLUEZ, m_path.c_str(), IFACE_ADAPTER, "StopDiscovery", nullptr, nullptr, "");
          m_bDiscovering = false;
        }
        r = sd_bus_call_method(bus, BLUEZ, m_path.c_str(), IFACE_ADAPTER, "StartDiscovery", &e, nullptr, "");
        if (r < 0) {
          // InProgress: someone else is discovering; it is just as good
          if (!sd_bus_error_has_name(&e, "org.bluez.Error.InProgress")) {
            err = "can not start discovery on " + m_adapter + ": " + busError(&e, r);
            sd_bus_error_free(&e);
            bOk = false;
            break;
          }
          sd_bus_error_free(&e);
        }
        else {
          m_bDiscovering = true;
        }
        lastStart = std::chrono::steady_clock::now();
      }

      // Signals
      while ((r = sd_bus_process(bus, nullptr)) > 0) {
      }
      if (r < 0) {
        err = std::string("D-Bus: ") + strerror(-r);
        bOk = false;
        break;
      }
      r = sd_bus_wait(bus, 200 * 1000);
      if (r < 0 && r != -EINTR) {
        err = std::string("D-Bus: ") + strerror(-r);
        bOk = false;
        break;
      }

      // Adapter gone or turned off?
      powered = 0;
      if (std::chrono::steady_clock::now() - m_lastCheck >= std::chrono::seconds(5)) {
        m_lastCheck = std::chrono::steady_clock::now();
        r = sd_bus_get_property_trivial(bus, BLUEZ, m_path.c_str(), IFACE_ADAPTER, "Powered", &e, 'b', &powered);
        sd_bus_error_free(&e);
        if (r < 0 || !powered) {
          err = "Bluetooth adapter " + m_adapter + ((r < 0) ? " is gone" : " was turned off");
          bOk = false;
          break;
        }
      }
    }

    sd_bus_slot_unref(slotAdded);
    sd_bus_slot_unref(slotChanged);
    return bOk;
  }

  // GetManagedObjects: the names of the devices BlueZ has seen
  void loadNames(sd_bus *bus)
  {
    sd_bus_message *reply = nullptr;
    sd_bus_error e        = SD_BUS_ERROR_NULL;
    int r = sd_bus_call_method(bus, BLUEZ, "/", IFACE_OBJMGR, "GetManagedObjects", &e, &reply, "");
    sd_bus_error_free(&e);
    if (r < 0) {
      return;
    }
    if (sd_bus_message_enter_container(reply, 'a', "{oa{sa{sv}}}") >= 0) {
      while (sd_bus_message_enter_container(reply, 'e', "oa{sa{sv}}") > 0) {
        const char *path = nullptr;
        sd_bus_message_read(reply, "o", &path);
        DeviceProps p;
        bool bDevice = false;
        readInterfaces(reply, p, bDevice);
        if (bDevice && path && !p.name.empty()) {
          m_names[path] = p.name;
        }
        sd_bus_message_exit_container(reply);
      }
    }
    sd_bus_message_unref(reply);
  }

  // a{sa{sv}}: the properties of org.bluez.Device1, if it is there
  static int readInterfaces(sd_bus_message *m, DeviceProps &p, bool &bDevice)
  {
    int r = sd_bus_message_enter_container(m, 'a', "{sa{sv}}");
    if (r < 0) {
      return r;
    }
    while ((r = sd_bus_message_enter_container(m, 'e', "sa{sv}")) > 0) {
      const char *iface = nullptr;
      if ((r = sd_bus_message_read(m, "s", &iface)) < 0) {
        return r;
      }
      if (iface && 0 == strcmp(iface, IFACE_DEVICE)) {
        bDevice = true;
        if ((r = readProps(m, p)) < 0) {
          return r;
        }
      }
      else if ((r = sd_bus_message_skip(m, "a{sv}")) < 0) {
        return r;
      }
      if ((r = sd_bus_message_exit_container(m)) < 0) {
        return r;
      }
    }
    if (r < 0) {
      return r;
    }
    return sd_bus_message_exit_container(m);
  }

  void report(const std::string &path, const DeviceProps &p)
  {
    if (path.compare(0, m_path.length() + 5, m_path + "/dev_") != 0) {
      return; // Another adapter
    }
    if (!p.name.empty()) {
      if (m_names.size() > 4096) {
        m_names.clear(); // Random addresses: do not grow for ever
        m_rssi.clear();
      }
      m_names[path] = p.name;
    }
    // An RSSI is an advertisement. So is new service or manufacturer data
    // (BTHome sensors and buttons): BlueZ does not signal an RSSI that
    // changed less than 8 dB, so use the last one.
    int rssi;
    if (p.bRssi) {
      if (m_rssi.size() > 4096) {
        m_rssi.clear(); // Random addresses: do not grow for ever
      }
      rssi         = p.rssi;
      m_rssi[path] = p.rssi;
    }
    else {
      auto itr = m_rssi.find(path);
      if (!p.bData || itr == m_rssi.end()) {
        return; // Not an advertisement
      }
      rssi = itr->second;
    }
    if (nullptr == m_cb) {
      return;
    }
    Advert adv;
    adv.address  = p.address.empty() ? addressOfPath(path) : p.address;
    auto it      = m_names.find(path);
    adv.name     = (it != m_names.end()) ? it->second : std::string();
    adv.rssi     = rssi;
    adv.bTxPower = p.bTxPower;
    adv.txPower  = p.txPower;
    if (!adv.address.empty()) {
      (*m_cb)(adv);
    }
  }

  static int onInterfacesAdded(sd_bus_message *m, void *userdata, sd_bus_error *)
  {
    BluezScanner *self = static_cast<BluezScanner *>(userdata);
    const char *path   = nullptr;
    if (sd_bus_message_read(m, "o", &path) < 0 || nullptr == path) {
      return 0;
    }
    DeviceProps p;
    bool bDevice = false;
    if (readInterfaces(m, p, bDevice) >= 0 && bDevice) {
      self->report(path, p);
    }
    return 0;
  }

  static int onPropertiesChanged(sd_bus_message *m, void *userdata, sd_bus_error *)
  {
    BluezScanner *self = static_cast<BluezScanner *>(userdata);
    const char *iface  = nullptr;
    if (sd_bus_message_read(m, "s", &iface) < 0 || nullptr == iface || 0 != strcmp(iface, IFACE_DEVICE)) {
      return 0;
    }
    DeviceProps p;
    if (readProps(m, p) >= 0) {
      const char *path = sd_bus_message_get_path(m);
      if (path) {
        self->report(path, p);
      }
    }
    return 0;
  }

  std::string m_adapter;
  std::string m_path;
  int m_cycle;
  bool m_bPowerOn;
  bool m_bDiscovering = false;
  const Callback *m_cb = nullptr;
  std::map<std::string, std::string> m_names; // Object path -> name
  std::map<std::string, int> m_rssi;          // Object path -> last RSSI
  std::chrono::steady_clock::time_point m_lastCheck;
};

} // namespace

std::unique_ptr<Scanner>
makeSystemScanner(const nlohmann::json &cfg)
{
  return std::unique_ptr<Scanner>(new BluezScanner(cfg));
}

} // namespace bt
