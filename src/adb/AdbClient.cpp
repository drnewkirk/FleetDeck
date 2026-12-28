#include "adb/AdbClient.hpp"
#include <sstream>
#include <algorithm>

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

void resolveUsbTransports(std::vector<Device>& devices,
    const std::function<ProcessResult(const std::vector<std::string>&)>& query) {
    // Windows ADB can omit usb: from devices -l. Use positive transport
    // evidence rather than assuming every serial-shaped endpoint is USB.
    auto trim=[](const std::string& s) {
        auto first=s.find_first_not_of(" \t\r\n");
        return first==std::string::npos?std::string{}:
            s.substr(first,s.find_last_not_of(" \t\r\n")-first+1);
    };
    auto unknown=[](const Device& d) {
        return d.authorized() && (d.transport.empty() || d.transport=="ADB");
    };
    if (!std::any_of(devices.begin(),devices.end(),unknown)) return;
    for(auto& d:devices) {
        if(!unknown(d)) continue;
        auto path=query({"-s",d.serial,"get-devpath"});
        auto value=trim(path.output);
        if(path.ok() && value.starts_with("usb:") && value.size()>4 &&
           value.find_first_of(" \t\r\n")==std::string::npos) d.transport="USB";
    }
    // ADB -d selects a physical USB transport and refuses ambiguous targets.
    // This fallback can prove a single USB connection even if devpath is unknown.
    if(std::any_of(devices.begin(),devices.end(),unknown)) {
        auto serial=query({"-d","get-serialno"});
        if(serial.ok()) {
            auto value=trim(serial.output);
            for(auto& d:devices) if(unknown(d) && d.serial==value) d.transport="USB";
        }
    }
}

DiscoveryResult discoverDevices(const std::string& adbPath) {
    DiscoveryResult result;
    result.process = runProcess(adbPath, {"devices", "-l"});
    if (result.process.ok()) {
        if (result.process.output.find("List of devices attached") == std::string::npos)
            result.process.error = "ADB did not return a device list";
        else {
            result.devices = parseDevices(result.process.output);
            resolveUsbTransports(result.devices,[&](const auto& args) {
                return runProcess(adbPath,args,std::chrono::seconds(3));
            });
        }
    }
    return result;
}
}
