#include "adb/AdbClient.hpp"
#include <sstream>

namespace fleetdeck {

std::vector<Device> parseDevices(const std::string& output) {
    std::vector<Device> devices;
    std::istringstream lines(output);
    std::string line;
    bool headerSeen = false;
    while (std::getline(lines, line)) {
        if (line.ends_with('\r')) line.pop_back();
        if (line == "List of devices attached") {
            headerSeen = true;
            continue;
        }
        if (!headerSeen || line.empty() || line.starts_with("*")
                || line.starts_with("adb:")) continue;

        std::istringstream fields(line);
        Device device;
        if (!(fields >> device.serial >> device.state)) continue;
        if (device.state == "no") {
            std::string next;
            if (fields >> next && next == "permissions") device.state = "no permissions";
        }
        if (device.state != "device" && device.state != "offline"
                && device.state != "unauthorized" && device.state != "no permissions"
                && device.state != "recovery" && device.state != "sideload"
                && device.state != "bootloader" && device.state != "rescue"
                && device.state != "authorizing" && device.state != "connecting")
            continue;
        std::string field;
        while (fields >> field) {
            if (field.starts_with("model:")) device.model = field.substr(6);
            else if (field.starts_with("product:")) device.product = field.substr(8);
            else if (field.starts_with("usb:")) device.transport = "USB";
            else if (field.starts_with("transport_id:") && device.transport.empty())
                device.transport = "ADB";
        }
        if (device.serial.starts_with("emulator-")) device.transport = "Emulator";
        else if (device.serial.find(':') != std::string::npos ||
                 device.serial.find("_adb-tls-connect") != std::string::npos)
            device.transport = "Wireless";
        devices.push_back(std::move(device));
    }
    return devices;
}

DiscoveryResult discoverDevices(const std::string& adbPath) {
    DiscoveryResult result;
    result.process = runProcess(adbPath, {"devices", "-l"});
    if (result.process.ok()) {
        if (result.process.output.find("List of devices attached") == std::string::npos)
            result.process.error = "ADB did not return a device list";
        else result.devices = parseDevices(result.process.output);
    }
    return result;
}
}
