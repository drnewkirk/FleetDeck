#pragma once
#include "adb/AdbClient.hpp"
#include "ui/InstallationView.hpp"
#include "ui/FleetView.hpp"
#include "ui/InventoryView.hpp"
#include "ui/SetupView.hpp"
#include "ui/ImportView.hpp"
#include "ui/BatchView.hpp"
#include <array>
#include <future>
#include <set>

namespace fleetdeck {

class DeviceView {
public:
    DeviceView();
    void draw();
private:
    void refresh();
    void drawDevices();
    Paths paths_;
    InstallationView installation_;
    FleetView fleet_;
    InventoryView inventory_;
    SetupView setup_;
    ImportView import_;
    BatchView batch_;
    void collect();
    std::array<char, 4096> adbPath_{};
    std::future<DiscoveryResult> discovery_;
    std::vector<Device> devices_;
    std::set<std::string> selected_;
    std::string status_ = "Connect a tablet and refresh.";
    std::string console_;
    bool failed_ = false;
};

void applyTheme();

}
