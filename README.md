# FleetDeck

Native, offline-first provisioning and support console for Operations Workstation.

For Linux and Windows release builds, see [RELEASE-TESTING.md](RELEASE-TESTING.md).
The included GitHub Actions workflow produces candidate archives after native
compile/test jobs succeed. Phase 6 and wireless deployment are deferred.

## Phase 5 (v0.5.0): experimental batch USB provisioning

The Provisioning > Batch (Experimental) tab combines Initial setup and
Configuration import for selected USB tablets. Multi-tablet physical testing
is pending. The existing single-device tabs are unchanged.

Select authorized USB devices, choose operations, acknowledge the experimental
status, and review the target list before starting. The job snapshots device
selections, APK paths, per-device effective profile and all switches.
Wi-Fi configuration is controlled by the fleet setting; autojoin is optional.
Disable auto-rotate initially follows the fleet setting. Kiosk is never enabled,
printers are not assigned, and installed apps are not replaced.

All selected devices are inventoried before the first write; duplicate hardware
serials or Bluetooth addresses are blocked. Already-completed tablets are
skipped. Each ready device is rechecked before running the existing setup
and import engines sequentially. The target hardware identity is verified again
before importing credentials. APK verification repeats for each tablet that
requires installation. One device's failure does not prevent other eligible
devices from running. Stop after current tablet finishes both selected phases
for the active device, then stops the queue. Stopping during preflight prevents
all writes. Partial changes are not rolled back; review inventory before
retrying. A completed configuration is never reimported by batch mode.

Select result rows to see individual logs, or copy the batch report. Logs are
held in memory and exclude the private payload. The batch engine uses the
existing stdin transfer and verification mechanisms; no wireless ADB operation
is introduced. The app should not be closed during a write; closing requests
a stop and waits for the active worker.

Run the CTest batch suite alongside existing tests. Simulated multi-device
tests cover independent failures, duplicate MACs, cancellation, already
provisioned devices, identity changes and prerequisites. Physical multi-tablet
and Windows validation remain outstanding.

## Phase 4C (v0.4.2): configuration import

After Initial setup completes, select the same USB tablet and open
Provisioning > Configuration import. Confirm the display name, URL and Wi-Fi
options. The current Fleet Configuration editor contents (including unsaved
changes and hardware-serial overrides) are used. Credentials are never shown
in the import confirmation or log.

The importer checks ownership, hardware serial, Bluetooth hardware address,
provider status and kiosk state. It constructs the Android provider's exact
version-2 seven-field payload from the version-3 FleetDeck profile. It sends
the payload via ADB shell -T content write stdin, without putting credentials
in arguments, temporary files, or captured process output. A random job ID
identifies the receipt. It does not reset existing credentials or automatically
retry a failed/uncertain transfer.

If Configure operational Wi-Fi is unchecked, the payload uses wifi:null and
leaves existing Wi-Fi settings alone. Otherwise the device must support API 33+
and the Android provider must confirm a saved profile with device MAC.
Enable Wi-Fi autojoin after verification is optional and requires Wi-Fi
configuration. The provider can confirm the autojoin request, not that the
tablet can reach the operational network. Test connection on site.

After an OK receipt, FleetDeck checks configured PIN, emergency password,
Bluetooth address, completed status, and (when requested) Wi-Fi device MAC.
It recreates MainActivity, leaving persistent kiosk disabled. Printer
assignment remains manual. The app's existing pairing barcode uses the
provisioned Bluetooth address. The provider receipt and configured flags are
the verification mechanism: the provider does not expose credentials or echo
the server URL/display label. Check these and the barcode on the tablet.

A failure after an OK receipt can leave a valid saved configuration. Review
inventory and the step that failed; do not reimport a completed tablet.
This phase does not add a standalone recovery action to enable a previously
deferred Wi-Fi profile; the existing Python enable-wifi operation or authorized
Android maintenance remains available.

The Linux private stdin and receipt-flow tests passed with a simulated tablet
and a real subprocess. The full JSON-dependent suite and GUI need a local
vcpkg build; Windows process transport and actual Android import require
physical validation.

## Phase 4B (v0.4.1): initial setup

Use one authorized USB tablet. The Provisioning tab now contains Inventory
and Initial setup. After choosing approved APKs in Installation Sources and
selecting the device, review the selected operations and confirm the serial.

Selected operations, in execution order:
1. Install Workstation if missing.
2. Establish and verify Workstation device ownership (if selected).
3. Install Browser Print if missing.
4. Grant and verify Workstation runtime permissions (Bluetooth on API 31+,
   camera and location).
5. Enable and verify the on-screen keyboard with a hardware keyboard.
6. Disable and verify auto-rotate. The initial checkbox default comes from
   the fleet profile unless manually changed for this session.

The job reruns inventory, checks the USB hardware serial and owner, and
verifies required APK package names and cryptographic signatures before any
write. For initial setup, packages already installed are skipped; the
installer requests no replacement with Android's -R flag. Existing signatures
are not replaced or compared in this phase. Verify the APK comes from your
approved source: signature verification does not identify a trusted publisher.
Signer SHA-256 fingerprints are shown in the setup log.

Choose AAPT from Android SDK build-tools, which also provides apksigner.
For Linux FleetDeck invokes the adjacent apksigner executable if available;
otherwise and on Windows it invokes Java with the adjacent lib/apksigner.jar.
Java must be available through JAVA_HOME or PATH. APK signatures are verified
for the selected device API level. A missing tool or invalid APK stops the
job before any writes.

Already-provisioned devices and devices in kiosk mode must not use initial
setup. Other owners, unknown status and extra users/accounts block the operation.
A failure stops subsequent steps; completed changes are not rolled back. Device
ownership is persistent and may need authorized removal or a factory reset.
After a failed or timed-out operation inspect the tablet and rerun inventory.

This pilot does NOT import credentials, provision Bluetooth or Wi-Fi, assign
printers, activate kiosk, remove owners, uninstall apps or reset devices.
It does not add factory reset restrictions. In-place updates and multi-device
write operations remain future milestones.

Core setup tests use a simulated ADB backend. They verify fail-closed behavior,
required APK checks before writing, non-replacing installs, resume behavior
and optional operations. Live Linux GUI, Android and Windows validation are
still required.

## Phase 4A (v0.4.0): inventory and device preflight

Select authorized devices on the Devices tab, open Provisioning, and click
Run preflight. Each selected connection is inspected in a background worker.
Select a result row to see details. Stop after current prevents further queued
checks; it does not interrupt an Android shell command already running.

The report includes physical serial, SDK, owner, installed package versions,
Bluetooth address, Android users, account count when relevant, keyboard and
rotation settings, and provisioning status from the existing Workstation
provider. The account count is parsed from Android's dump; account names
and raw dump output are not displayed or written to logs.

Eligibility is advisory, not approval to modify a tablet:
- New candidate: basic ownership, package, hardware identity, user and account
  checks passed. Actual device-owner eligibility and signing compatibility
  still need verification.
- Incomplete setup: Workstation owns the tablet but provisioning is incomplete.
- Already provisioned: use an in-place update rather than importing settings again.
- Exit kiosk first: maintenance is needed before initial provisioning.
- Blocked or review required: ownership, identity, prerequisites or status cannot
  safely be assumed. USB and wireless connections reporting duplicate hardware
  serials or Bluetooth addresses are blocked in the report.

This step runs only read queries and never installs APKs, establishes device
ownership, configures Wi-Fi, changes settings or enters kiosk. It does not
validate APK signatures or profile compatibility with a particular tablet;
those checks are planned before write operations. Results are a snapshot,
not a persistent authorization. Device checks need to be repeated before writes.

The inventory tests can run independently of the GUI and JSON library:
```sh
g++ -std=c++20 -pthread -Isrc tests/InventoryTests.cpp src/provision/Inventory.cpp src/adb/Process.cpp -o /tmp/fleetdeck_inventory_tests
/tmp/fleetdeck_inventory_tests
```
The same tests are registered with CTest.

## Phase 3 (v0.3.0)

The Fleet Configuration tab edits private provisioning profiles. Open a previous
Python schema-version-2 fleet JSON, or create a new profile. Save As to a new
file when importing version 2; FleetDeck writes version 3 and refuses to
overwrite a legacy profile or unrelated JSON. The Python script still requires
the original v2 file. This milestone does not provision tablets.

- Fleet defaults: display name, web URL, administrator PIN, emergency password,
  and WPA2-Personal SSID/password. Credentials are shown while typing unless
  Hide passwords is selected.
- Fleet switches: configure operational Wi-Fi (optional) and disable auto-rotate
  (on by default). Wi-Fi configuration always specifies the device MAC.
- Device overrides: add a physical tablet serial manually or from an authorized
  USB device. Each enabled field overrides the fleet default; unchecked fields
  inherit it. Wi-Fi is overridden as a group. Wireless connection endpoints
  are not physical serials and are deliberately not used as override keys.
- Bluetooth addresses will be acquired during provisioning. Printer assignment
  stays manual and initial kiosk activation stays off.
- Validate, Save, and Save As do not run ADB or modify Android settings.

The version-3 format extends version 2 with an options object
(configure_wifi, disable_auto_rotate) and a devices object keyed by serial.
Each device entry holds only the overridden fields. The application's display
name remains the Operations button label, not the signed APK package name.
PINs are strings so leading zeros are preserved.

By default the editor uses the FleetDeck user configuration directory.
The last opened/saved profile path is remembered in paths.conf. Prefer saving
private profiles outside the Git repository. They contain plaintext credentials.
On Linux, new/updated profiles are written atomically with mode 0600. On Windows,
the selected directory's ACL is inherited; choose a private user directory.
Saving is explicit. Open and New prompt before discarding edits; closing the
application does not automatically save edits.

The core test suite includes JSON validation, legacy import, round-trip,
override inheritance, optional Wi-Fi, and malformed-input tests. The Phase 3
GUI and new JSON-dependent tests require a local build with vcpkg.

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
  pkgconf-pkg-config autoconf autoconf-archive automake libtool perl-core dbus-devel gtk3-devel \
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
