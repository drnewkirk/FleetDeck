# FleetDeck

Native, offline-first provisioning and support console for Operations Workstation.

## Phase 2 (v0.2.0)

FleetDeck discovers ADB devices using `adb devices -l`, displays model and
transport, and lets users select authorized tablets. The new Installation
Sources tab has native file pickers for the Workstation and Browser Print APKs,
along with an AAPT inspection tool that displays each package name and version
and flags mismatched packages. Select Inspect APKs after choosing files.

FleetDeck locates ADB in the Android SDK environment, standard SDK directories,
or PATH. It also searches installed numeric build-tools releases for aapt or
aapt2. Browse or type paths manually when automatic discovery fails.

File paths are saved locally in `~/.config/FleetDeck/paths.conf` (or
`$XDG_CONFIG_HOME/FleetDeck/paths.conf`) on Linux and
`%LOCALAPPDATA%/FleetDeck/paths.conf` on Windows. These settings contain only
file locations, not fleet credentials. Browse actions save paths automatically;
typed APK paths can be saved with Save paths. Successful ADB refreshes also
save paths. No APKs or platform tools are bundled.

Device discovery and APK inspection run off the GUI thread. This milestone
does not modify tablets, install APKs, or verify APK signatures. Previously
connected wireless ADB devices appear in the table; pairing/connect controls
will be added later.

For an existing CLion project, merge the updated files into the project and
reload CMake, keeping your existing vcpkg toolchain option.

## CLion setup on Fedora

Install prerequisites if needed:

```sh
sudo dnf install gcc-c++ cmake ninja-build git curl zip unzip tar \
  pkgconf-pkg-config autoconf autoconf-archive automake libtool dbus-devel gtk3-devel \
  libX11-devel libXext-devel libXrandr-devel libXinerama-devel \
  libXcursor-devel libXi-devel mesa-libGL-devel wayland-devel \
  wayland-protocols-devel libxkbcommon-devel
```

Install vcpkg once, if not already installed:

```sh
git clone https://github.com/microsoft/vcpkg.git ~/vcpkg
~/vcpkg/bootstrap-vcpkg.sh -disableMetrics
```

1. Extract this folder and open the FleetDeck directory in CLion.
2. In Settings > Build, Execution, Deployment > CMake, select the Debug profile.
3. Add this CMake option, using your actual absolute path (no literal placeholder):
   `-DCMAKE_TOOLCHAIN_FILE=/home/YOUR_USER/vcpkg/scripts/buildsystems/vcpkg.cmake`
4. Reload CMake. Manifest mode will build/install dependencies if needed.
5. Select the FleetDeck target and Run. Check that `adb devices -l` works on the host.
6. Connect a tablet over USB, authorize debugging if required, and click Refresh.
   If the IDE cannot locate ADB, enter its absolute executable path in the app.

The first dependency build requires external internet on the development computer.
The compiled application is intended to run with ADB on an offline network.

## CLion setup on Windows (planned validation)

Use the Visual Studio C++ Build Tools with the Windows SDK and a CLion toolchain
configured to use MSVC. Install standalone Android platform-tools and authorize
USB debugging as necessary; Samsung USB drivers may be needed.

In PowerShell (with Git installed):
```powershell
git clone https://github.com/microsoft/vcpkg.git C:\vcpkg
& C:\vcpkg\bootstrap-vcpkg.bat -disableMetrics
```

Use CMake options in the CLion profile:
```
-DCMAKE_TOOLCHAIN_FILE=C:/vcpkg/scripts/buildsystems/vcpkg.cmake -DVCPKG_TARGET_TRIPLET=x64-windows
```

The project contains both Windows and Linux process implementations. The Windows
build and deployment package have not yet been validated.

## Core tests

```sh
cmake -S . -B build-core -DFLEETDECK_BUILD_GUI=OFF
cmake --build build-core
ctest --test-dir build-core --output-on-failure
```

No Android hardware is needed to run core tests. Linux tests were also run with
G++ directly. The Phase 1 GUI was tested on Fedora by the project owner. The updated GUI, native file dialogs and Windows build still need validation.

## Planned milestones

- Fleet JSON file picker and signature verification before installation.
- Fleet configuration editor with the existing private JSON format and credentials.
- Selectable provisioning steps with validation and safe defaults (network optional,
  device MAC required when operational Wi-Fi is selected, auto-rotate off,
  initial kiosk off).
- Port and verify the Python provisioning operations one by one, including in-place
  updates, inventory, device ownership, Browser Print, tablet Bluetooth address,
  keyboard options, and maintenance.
- Authorized wireless ADB pairing and connect, batch execution, per-device reports.
- Native Windows/Linux release packaging and physical device validation.

Private fleet profiles, signing keys, APKs and logs are excluded from Git.
The real provisioning workflow is still provided by the existing Python script.
