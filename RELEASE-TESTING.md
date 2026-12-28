# FleetDeck 0.5.0 - live testing candidate

This is the Phase 5 baseline: discovery, installation sources, fleet JSON,
inventory, initial setup, configuration import and experimental batch USB.
No Phase 6 maintenance or wireless features are included.

## Build both operating systems with GitHub Actions

1. Commit the source and .github/workflows/release-build.yml to your FleetDeck
   repository. Do not commit real fleet profiles, APKs, release keys or passwords.
2. Open the repository in a browser, select **Actions**, then **FleetDeck release
   builds**, then **Run workflow**. The workflow must be present on the default
   branch before manual dispatch is available.
3. The workflow input selects a vcpkg Git tag or commit. Prefer the full revision
   of the vcpkg checkout used by the known-good local Linux build
   (`git -C ~/vcpkg rev-parse HEAD`). The default is the upstream 2026.10.16
   release tag, not a claim that this tag has been tested on your tablets.
4. Wait for both jobs to build and pass CTest. Download the two artifacts
   from the completed workflow run. Each artifact contains an archive and
   SHA-256 checksum; BUILD.txt inside each archive records the source and
   dependency manager revision.

The Linux build uses Ubuntu 24.04 x64 as its baseline and passes a software
OpenGL launch smoke check on success. The Windows build uses Visual Studio
2022 x64 with static vcpkg dependencies and MSVC runtime; the tests run
without physical USB devices. Windows GUI and live provisioning must be
tested on the intended PC. No installer or automatic GitHub Release is
created. Promote the artifacts only after live testing.

## Local build on Linux (existing CLion/vcpkg setup)

From a terminal in the project root:

```bash
cmake -S . -B build-release -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_TOOLCHAIN_FILE="$HOME/vcpkg/scripts/buildsystems/vcpkg.cmake" \
  -DVCPKG_TARGET_TRIPLET=x64-linux -DBUILD_TESTING=ON
cmake --build build-release --parallel 2
ctest --test-dir build-release --output-on-failure
cmake --install build-release --prefix "$PWD/dist/FleetDeck"
./dist/FleetDeck/FleetDeck
```

Use the bundled CLion CMake executable if cmake is not on PATH, or build in
CLion with a new Release CMake profile and the same toolchain. Do not reuse a
Debug directory. This links to system desktop and graphics libraries; the
Linux archive is not a universal AppImage. Run `ldd FleetDeck` to identify
missing runtime libraries. If needed, build locally on your Linux distribution.

## Local Windows build (Visual Studio 2022 x64)

Install Visual Studio Build Tools with Desktop development with C++, CMake,
Git and vcpkg. Bootstrap vcpkg. Set VCPKG_ROOT to its local directory. In a
Developer PowerShell for Visual Studio:

```powershell
cmake -S . -B build-release -G "Visual Studio 17 2022" -A x64 "-DCMAKE_TOOLCHAIN_FILE=$env:VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake" -DVCPKG_TARGET_TRIPLET=x64-windows-static -DBUILD_TESTING=ON
cmake --build build-release --config Release
ctest --test-dir build-release -C Release --output-on-failure
cmake --install build-release --config Release --prefix "$PWD/dist/FleetDeck"
.\dist\FleetDeck\FleetDeck.exe
```

## Provisioning PC prerequisites (both platforms)

- OpenGL 3.3-capable graphics driver. Linux also needs its normal desktop
  libraries and file-dialog service.
- Android SDK Platform-Tools, compatible SDK Build-Tools (aapt/aapt2 and
  lib/apksigner.jar) and Java available through JAVA_HOME or PATH. FleetDeck
  finds standard Android Studio SDK locations; browse to the tools if needed.
  On Windows use adb.exe and aapt.exe, not .bat wrappers; signature verification
  invokes java.exe with the SDK apksigner.jar.
- Windows Samsung USB driver as needed; Linux appropriate USB permissions.
- Authorized USB debugging on the tablet.
- Locally supplied Operations Workstation release APK, authorized Zebra Browser
  Print APK and private fleet JSON. The app does not bundle or download these.
- No internet is required during device provisioning if all prerequisites
  and files have already been installed locally.

Windows ADB sometimes omits usb: transport details from device listings.
FleetDeck probes ambiguous authorized endpoints using get-devpath and falls
back to adb -d get-serialno for a single USB target. Unknown/ambiguous
transports remain blocked. Multi-device Windows USB identification is
experimental and needs a hardware test.

## Live test checklist (each OS)

- Start the executable, browse for all three SDK/APK paths, close and reopen.
  Confirm paths persist. No administrator permissions should be needed simply
  to run the GUI.
- Connect one authorized fresh tablet. Refresh and verify authorized USB.
- Inspect APKs (package names and versions); load a copy of private fleet JSON.
- Run inventory. Complete initial setup and configuration import separately.
- Verify the provisioned credentials work, Bluetooth barcode is correct,
  WebView opens the configured URL, auto-rotate is off, operational Wi-Fi
  uses device MAC when selected, and kiosk stays off immediately after import.
- Manually assign the printer in Browser Print and confirm scanner operation.
- Enable persistent kiosk manually, reboot, verify recovery.
- Repeat with Wi-Fi omitted using a separate fresh test tablet.
- If enough cables are available, test the Experimental Batch tab.
- Confirm neither the logs nor the build archive contains real credentials.

Keep the release candidate separate from production until both platforms have
been confirmed. Archive includes third-party notices from vcpkg where
available. Review dependency license obligations before external distribution.
