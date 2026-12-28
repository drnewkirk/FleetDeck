#pragma once
#include "adb/Process.hpp"
#include <functional>

namespace fleetdeck {

struct Device {
    std::string serial;
    std::string state;
    std::string model;
    std::string product;
    std::string transport;
    [[nodiscard]] bool authorized() const { return state == "device"; }
};

struct DiscoveryResult {
    ProcessResult process;
    std::vector<Device> devices;
};

// Parses adb devices -l output. Unauthorized/offline devices remain visible.
std::vector<Device> parseDevices(const std::string& output);
// Resolve unlabeled USB transports using read-only ADB queries.
void resolveUsbTransports(std::vector<Device>& devices,
    const std::function<ProcessResult(const std::vector<std::string>&)>& query);
DiscoveryResult discoverDevices(const std::string& adbPath);

}
