# Install the driver

Every [release](https://github.com/grodansparadis/vscpl2drv-btdetect/releases) has packages for all platforms. The checksums are in SHA256SUMS, and the manual is attached as a PDF.

| Platform | Package |
| --- | --- |
| Debian, Ubuntu (64-bit PC) | `vscpl2drv-btdetect_<version>_amd64.deb` |
| Raspberry Pi OS 13 (trixie), 64-bit | `vscpl2drv-btdetect_<version>_arm64_trixie.deb` |
| Raspberry Pi OS 13 (trixie), 32-bit | `vscpl2drv-btdetect_<version>_armhf_trixie.deb` |
| Raspberry Pi OS 12 (bookworm), 64-bit | `vscpl2drv-btdetect_<version>_arm64_bookworm.deb` |
| Raspberry Pi OS 12 (bookworm), 32-bit | `vscpl2drv-btdetect_<version>_armhf_bookworm.deb` |
| Fedora, RHEL and similar | `vscpl2drv-btdetect-<version>-1.x86_64.rpm` |
| Other Linux | `vscpl2drv-btdetect_<version>_Linux-x86_64.tar.gz` |
| macOS (Apple Silicon) | `vscpl2drv-btdetect_<version>_Darwin-arm64.tar.gz` |
| Windows (64-bit) | `vscpl2drv-btdetect_<version>_Windows-AMD64.zip` |

`cat /etc/os-release` shows which Raspberry Pi OS release you have (`VERSION_CODENAME`). Take the package for that release: trixie renamed the OpenSSL library package (`libssl3t64`).

## Install with apt

Released packages (`vscpl2drv-btdetect`) are served by the signed VSCP apt repository
[apt.vscp.org](https://apt.vscp.org), for Debian and Raspberry Pi OS (bookworm and trixie) and Ubuntu (jammy and noble).
Add the repository once:

```bash
curl -fsSL https://apt.vscp.org/vscp-archive-keyring.gpg \
  | sudo tee /usr/share/keyrings/vscp-archive-keyring.gpg >/dev/null
. /etc/os-release
echo "deb [signed-by=/usr/share/keyrings/vscp-archive-keyring.gpg] https://apt.vscp.org/ $VERSION_CODENAME main" \
  | sudo tee /etc/apt/sources.list.d/vscp.list
sudo apt update
```

then install with

```bash
sudo apt install vscpl2drv-btdetect
```

and `sudo apt upgrade` brings new releases. Not every release is built for
every distribution and architecture: if apt does not find the package or the
newest version, take it from the
[releases page](https://github.com/grodansparadis/vscpl2drv-btdetect/releases). See the
[VSCP apt repository](https://github.com/grodansparadis/vscp/wiki/VSCP-apt-repository) wiki page for more.

## Linux

```bash
sudo apt install ./vscpl2drv-btdetect_<version>_amd64.deb
```

The package needs libsystemd, OpenSSL and expat, and recommends BlueZ (the `bluez` package, which Raspberry Pi OS has). It installs:

| File | |
| --- | --- |
| /var/lib/vscp/drivers/level2/libvscpl2drv-btdetect.so | The driver |
| /usr/share/vscpl2drv-btdetect/btdetect.json | A sample configuration |
| /usr/share/man/man1/vscpl2drv-btdetect.1 | The man page |

Copy the sample configuration to where the daemon keeps its driver configurations, and edit it (see [Configure the driver](./configure.md)):

```bash
sudo cp /usr/share/vscpl2drv-btdetect/btdetect.json /etc/vscp/btdetect.json
```

### Bluetooth access

The driver talks to BlueZ, the Bluetooth service, over the system D-Bus. The user the daemon runs as (vscp) must be allowed to: add it to the group `bluetooth`, and restart the daemon:

```bash
sudo usermod -aG bluetooth vscp
sudo systemctl restart vscpd
```

The Bluetooth adapter must be on, and must have Bluetooth LE (Bluetooth 4.0 or newer). Check with `bluetoothctl show`: the adapter is `Powered: yes`, and `Roles` lists `central`. The built-in Bluetooth of the Raspberry Pi 3, 4, 5 and Zero 2 W has LE. Old USB dongles for Bluetooth 2 or 3 do not, and the driver says so in its log. With `"power-on": true` in the `scanner` block, the driver turns the adapter on itself. [Good to know](./notes.md#the-adapter-must-have-bluetooth-le) shows how to find an adapter with LE when there are two.

## macOS

Install the libraries with Homebrew, and unpack the archive:

```bash
brew install openssl@3 expat
sudo mkdir -p /var/lib/vscp/drivers/level2
sudo tar -xzf vscpl2drv-btdetect_<version>_Darwin-arm64.tar.gz -C /
```

macOS asks before a program may use Bluetooth. Allow it for the program that runs the daemon (or for the Terminal, when the daemon is started from it) in *System Settings, Privacy & Security, Bluetooth*. Without that the driver logs "no Bluetooth access". See [Good to know](./notes.md#the-daemon-needs-bluetooth-access).

## Windows

Unpack the zip archive, for example in `C:\Program Files\vscp\drivers\level2`. Keep the DLLs from the archive in the same folder as `vscpl2drv-btdetect.dll`. A sample configuration is in `config\btdetect.json`. Windows 10 version 2004 or newer is needed, with Bluetooth turned on. The driver uses the Bluetooth adapter Windows uses.

## Add the driver to the daemon

### The VSCP daemon (vscpd)

Add the driver to the `level2` list in `/etc/vscp/vscpd.json`:

```json
"drivers": {
  "level2": [
    {
      "enable": true,
      "name": "btdetect",
      "path-driver": "/var/lib/vscp/drivers/level2/libvscpl2drv-btdetect.so",
      "path-config": "/etc/vscp/btdetect.json",
      "guid": "FF:FF:FF:FF:FF:FF:FF:F5:05:00:00:00:00:00:00:01"
    }
  ]
}
```

Then restart the daemon with `sudo systemctl restart vscpd`.

* **name**: A name for the driver, which the daemon shows and logs.
* **path-driver**: The driver library.
* **path-config**: The configuration file. It can also be the JSON configuration itself, as a string that starts with `{`.
* **guid**: The driver's GUID. The events of the driver have it (or, with `guid-from-address`, it with the device's address in the last six bytes). Every driver needs a GUID of its own. How to get GUIDs is described [here](https://grodansparadis.github.io/vscp-doc-spec/#/./vscp_globally_unique_identifiers). The last byte is the driver's nickname for Level I register access, unless the configuration sets `nickname`.

### The VSCP MQTT daemon (mqttvscpd)

The driver entry in `/etc/vscp/mqttvscpd.json` is the same. The events are then published on the daemon's MQTT topics.

## The driver's log

With `"file-enable-log": true` in the configuration, the driver logs to `/var/log/vscp/vscpl2drv-btdetect.log`. The folder must be writable for the user the daemon runs as (vscp). The daemons create it.

[filename](./bottom-copyright.md ':include')
