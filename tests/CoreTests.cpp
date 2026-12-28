#include "adb/AdbClient.hpp"
#include "config/Paths.hpp"
#include "config/FleetConfig.hpp"
#include "apk/ApkInfo.hpp"
#include <fstream>
#include <iostream>
#include <cstdlib>
#include <thread>

using namespace fleetdeck;

void check(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        std::exit(1);
    }
}

int main(int argc, char** argv) {
    if (argc > 1 && std::string(argv[1]) == "--slow") {
        std::this_thread::sleep_for(std::chrono::seconds(3));
        return 0;
    }
    if (argc > 2 && std::string(argv[1]) == "--child") {
        std::cout << argv[2] << "\n";
        std::cerr << "stderr test\n";
        return 7;
    }

    auto devices = parseDevices(
        "* daemon started successfully\r\n"
        "List of devices attached\r\n"
        "TEST001 device usb:1-1 product:tablet model:SM_X308U transport_id:5\r\n"
        "192.0.2.20:5555 device product:tablet model:SM_X308U transport_id:6\n"
        "TEST002 unauthorized transport_id:7\n"
        "TEST003 offline\n"
        "TEST004 no permissions (missing udev rules)\n");
    check(devices.size() == 5, "all device states parsed");
    check(devices[0].authorized() && devices[0].transport == "USB", "authorized USB");
    check(devices[0].model == "SM_X308U", "model parsed");
    check(devices[1].transport == "Wireless", "network transport");
    check(!devices[2].authorized() && devices[2].state == "unauthorized", "unauthorized");
    check(!devices[3].authorized(), "offline");
    check(devices[4].state == "no permissions", "USB permissions");
    check(parseDevices("List of devices attached\n\n").empty(), "empty list");
    check(parseDevices("adb: failed to check server version\n").empty(), "no header");
    const auto process = runProcess(argv[0], {"--child", "a literal & with spaces"});
    check(process.exitCode == 7 && !process.timedOut, "child exit code");
    check(process.output.find("a literal & with spaces") != std::string::npos,
          "shell-free argument handling");
    check(process.output.find("stderr test") != std::string::npos, "stderr captured");
    const auto slow = runProcess(argv[0], {"--slow"}, std::chrono::milliseconds(150));
    check(slow.timedOut && !slow.ok(), "process timeout");
    const auto missing = runProcess("fleetdeck-nonexistent-executable-01234", {});
    check(!missing.ok() && !missing.error.empty(), "missing executable handled");

    const auto apk = parseBadging("package: name='com.example.workstation' versionCode='2' versionName='1.0.0-rc2'\n");
    check(apk.valid() && apk.packageName == WorkstationPackage
          && apk.versionName == "1.0.0-rc2" && apk.versionCode == "2", "APK metadata parsed");
    const auto wrong = parseBadging("package: name='other.app' versionCode='1' versionName='1'\n");
    check(wrong.valid() && wrong.packageName != BrowserPrintPackage, "wrong APK distinguished");
    check(!parseBadging("error: invalid APK").valid(), "invalid metadata rejected");

    const auto temp = fs::temp_directory_path() / ("fleetdeck-tests-" +
        std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directories(temp);
    Paths paths{"adb path with spaces", "aapt path", "a/b with spaces.apk", "C:\\test\\print.apk", "private fleet.json"};
    std::string error;
    check(savePaths(temp / "paths.conf", paths, error), "paths saved");
    const auto loaded = loadPaths(temp / "paths.conf");
    check(loaded.adb == paths.adb && loaded.aapt == paths.aapt &&
          loaded.workstationApk == paths.workstationApk &&
          loaded.browserPrintApk == paths.browserPrintApk &&
          loaded.fleetProfile == paths.fleetProfile, "paths restored exactly");
#ifdef _WIN32
    const char* adbName = "adb.exe";
    const char* aaptName = "aapt.exe";
#else
    const char* adbName = "adb";
    const char* aaptName = "aapt";
#endif
    for (const auto* version : {"9.0.0", "36.0.0"}) {
        auto dir = temp / "build-tools" / version;
        fs::create_directories(dir);
        std::ofstream(dir / aaptName) << "fixture";
    }
    check(findAapt(pathText(temp / "platform-tools" / adbName)) ==
          pathText(temp / "build-tools" / "36.0.0" / aaptName), "latest numeric build-tools version");
    check(!inspectApk("aapt", pathText(temp / "missing.apk")).valid(), "missing APK rejected");
    Json fleet = newFleet();
    check(!validateFleet(fleet).empty(), "blank fleet rejected");
    fleet["operations_url"] = "http://192.0.2.10/operations";
    fleet["admin_pin"] = "012345";
    fleet["emergency_password"] = "example-only";
    fleet["wifi"]["ssid"] = "Test network";
    fleet["wifi"]["password"] = "example & pass";
    check(validateFleet(fleet).empty(), "valid fleet");
    fleet["devices"]["TEST001"] = {{"operations_label","Receiving"}};
    check(effectiveConfig(fleet,"TEST001")["operations_label"] == "Receiving", "override applied");
    check(effectiveConfig(fleet,"TEST002")["operations_label"] == "Operations", "defaults inherited");
    check(effectiveConfig(fleet,"TEST001")["admin_pin"] == "012345", "PIN preserves leading zero");
    auto payload = providerPayload(effectiveConfig(fleet,"TEST001"),"AC:12:34:56:78:90");
    check(payload.size()==7 && payload["schema_version"]==2 &&
          payload["operations_label"]=="Receiving" && payload["admin_pin"]=="012345" &&
          payload["bluetooth_address"]=="AC:12:34:56:78:90" &&
          payload["wifi"]["mac_randomization"]=="none" && !payload.contains("options"),
          "provider schema and override");
    auto skip = effectiveConfig(fleet,"TEST001");
    skip["options"]["configure_wifi"]=false;
    check(providerPayload(skip,"AC:12:34:56:78:90")["wifi"].is_null(),"optional Wi-Fi payload");
    check(saveFleet(temp / "fleet.json",fleet,error), "fleet saved");
#ifndef _WIN32
    check((fs::status(temp / "fleet.json").permissions() &
          (fs::perms::group_all | fs::perms::others_all)) == fs::perms::none, "private profile permissions");
#endif
    Json restored;
    bool legacy = false;
    check(loadFleet(temp / "fleet.json",restored,legacy,error) && !legacy && restored == fleet,
          "fleet roundtrip");
    auto old = fleet;
    old.erase("devices"); old.erase("options"); old["schema_version"] = 2;
    std::ofstream(temp / "legacy.json") << old.dump();
    check(loadFleet(temp / "legacy.json",restored,legacy,error) && legacy &&
          restored["schema_version"] == 3, "import legacy");
    fleet["options"]["configure_wifi"] = false;
    fleet["wifi"]["ssid"] = ""; fleet["wifi"]["password"] = "";
    check(validateFleet(fleet).empty(), "Wi-Fi optional");
    fleet["options"]["configure_wifi"] = true;
    check(!validateFleet(fleet).empty(), "missing Wi-Fi rejected when enabled");
    fleet["options"]["configure_wifi"] = false;
    fleet["devices"]["TEST001"]["admin_pin"] = "123";
    check(!validateFleet(fleet).empty(), "invalid per-device PIN rejected");
    fleet["devices"]["TEST001"].erase("admin_pin");
    fleet["operations_url"] = "https://name:password@example.invalid/";
    check(!validateFleet(fleet).empty(), "URL credentials rejected");
    std::ofstream(temp / "invalid.json") << "{\"admin_pin\":\"secret-example\", malformed";
    auto before = restored;
    check(!loadFleet(temp / "invalid.json",restored,legacy,error) && restored == before &&
          error.find("secret-example") == std::string::npos, "invalid JSON safe failure");
    fs::remove_all(temp);

    std::cout << "FleetDeck core tests passed.\n";
}
