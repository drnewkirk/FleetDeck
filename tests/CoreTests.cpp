#include "adb/AdbClient.hpp"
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

    std::cout << "FleetDeck core tests passed.\n";
}
