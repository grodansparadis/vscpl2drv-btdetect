# Build the driver from source

The driver is built with CMake 3.16 or newer and a C++17 compiler.

CMake downloads the VSCP sources the driver uses with FetchContent, at a fixed commit that `cmake/vscp-sources.cmake` names. It also downloads nlohmann/json and spdlog. Every download is checked against its SHA256.

To build against a local vscp checkout instead, add `-DFETCHCONTENT_SOURCE_DIR_VSCP_SOURCES=/path/to/vscp`. With `-DFETCHCONTENT_FULLY_DISCONNECTED=ON`, the sources downloaded before are used without network access.

The Bluetooth code uses only what each system has. Other than that, the driver needs Expat and OpenSSL (for the VSCP helper code).

| System | Bluetooth | Library |
| --- | --- | --- |
| Linux | BlueZ over D-Bus | sd-bus of libsystemd |
| Windows | WinRT BluetoothLEAdvertisementWatcher | C++/WinRT, in the Windows SDK |
| macOS | CoreBluetooth | the CoreBluetooth framework |

## Linux (also Raspberry Pi)

```bash
sudo apt install build-essential cmake git pandoc \
                 libsystemd-dev libssl-dev libexpat1-dev
git clone https://github.com/grodansparadis/vscpl2drv-btdetect.git
cd vscpl2drv-btdetect
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
```

The driver is `build/libvscpl2drv-btdetect.so`. Then:

* install it in /var/lib/vscp/drivers/level2 with `sudo cmake --install build`;
* or make packages (deb, rpm, tar.gz, zip) in the build folder with `cd build && cpack`.

pandoc makes the man page; without pandoc, the build leaves out the man page.

### Tests

```bash
ctest --test-dir build --output-on-failure
```

There are two tests. Neither needs Bluetooth.

* **presence** checks the configuration, matching by address and name, RSSI limits, timeouts and the event templates.
* **driver** loads the driver and runs it with the *simulated scanner*: the configuration's `simulate` list plays advertisements. It checks the arrival and leave events, report-all, own event templates, guid-from-address and the registers.

### Cross-compiling for the Raspberry Pi

On Debian or Ubuntu, for 64-bit Raspberry Pi OS (use `armhf` and `arm-linux-gnueabihf` for 32-bit):

```bash
sudo dpkg --add-architecture arm64
sudo apt update
sudo apt install g++-aarch64-linux-gnu libsystemd-dev:arm64 libssl-dev:arm64 libexpat1-dev:arm64
cmake -S . -B build-arm64 -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_SYSTEM_NAME=Linux -DCMAKE_SYSTEM_PROCESSOR=aarch64 \
  -DCMAKE_C_COMPILER=aarch64-linux-gnu-gcc -DCMAKE_CXX_COMPILER=aarch64-linux-gnu-g++ \
  -DSYSTEMD_LIBRARY=/usr/lib/aarch64-linux-gnu/libsystemd.so \
  -DCPACK_DEBIAN_PACKAGE_ARCHITECTURE=arm64 -DBUILD_TESTING=OFF
cmake --build build-arm64 -j
cd build-arm64 && cpack -G DEB
```

Build on the Debian release the package is for (bookworm or trixie): the package's dependencies are those of the build system (`libssl3` or `libssl3t64`).

## macOS

Install the Xcode command line tools (`xcode-select --install`) and [Homebrew](https://brew.sh), then:

```bash
brew install cmake pandoc openssl@3 expat
git clone https://github.com/grodansparadis/vscpl2drv-btdetect.git
cd vscpl2drv-btdetect
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_PREFIX_PATH="$(brew --prefix openssl@3);$(brew --prefix expat)"
cmake --build build -j
ctest --test-dir build --output-on-failure
```

The driver is `build/libvscpl2drv-btdetect.dylib`. `cpack` makes tar.gz and zip archives.

## Windows

You need Visual Studio 2022 or newer, with "Desktop development with C++" and a Windows 10 SDK 10.0.19041 or newer (both are in the default installation), and [vcpkg](https://vcpkg.io) for the libraries.

In a *Developer PowerShell for VS*:

```powershell
git clone https://github.com/microsoft/vcpkg.git C:\vcpkg
C:\vcpkg\bootstrap-vcpkg.bat
C:\vcpkg\vcpkg install openssl:x64-windows expat:x64-windows pthreads:x64-windows

git clone https://github.com/grodansparadis/vscpl2drv-btdetect.git
cd vscpl2drv-btdetect
cmake -S . -B build -A x64 `
  -DCMAKE_TOOLCHAIN_FILE=C:/vcpkg/scripts/buildsystems/vcpkg.cmake `
  -DVCPKG_TARGET_TRIPLET=x64-windows
cmake --build build --config Release
```

The Bluetooth scanner for Windows (`src/scanner-winrt.cpp`) uses C++/WinRT, which needs C++20 coroutines, so CMake compiles that one file with `/std:c++20`; the rest is C++17. Newer Visual Studio versions refuse the older coroutines C++/WinRT would use with C++17 (error STL1011). See also [How the driver scans](./notes.md#how-the-driver-scans).

The driver is `build\Release\vscpl2drv-btdetect.dll`. vcpkg copies the DLLs it needs next to it, and they must stay together.

* To make a zip archive with the driver, its DLLs, the license and a sample configuration, run `cpack --config build/CPackConfig.cmake -G ZIP -C Release`.
* With [NSIS](https://nsis.sourceforge.io) installed, `-G NSIS` makes an installer.

## Build artifacts from CI

Every push builds the driver on GitHub Actions for:

* Linux;
* Windows;
* macOS;
* Raspberry Pi, 32-bit and 64-bit, for bookworm and trixie.

Each platform has its own workflow and status badge. The tests run on Linux and macOS. To download the newest packages of a branch, with their checksums checked, run:

```bash
scripts/download-artifacts.sh
```

It needs the [GitHub CLI](https://cli.github.com), signed in with `gh auth login`.

[filename](./bottom-copyright.md ':include')
