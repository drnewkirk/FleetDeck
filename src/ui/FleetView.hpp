#pragma once
#include "config/FleetConfig.hpp"
#include "adb/AdbClient.hpp"
namespace fleetdeck {
class FleetView {
public:
    explicit FleetView(Paths& paths);
    void draw(const std::vector<Device>& devices);
    const Json& configuration() const { return fleet_; }
    bool disableAutoRotate() const { return fleet_.at("options").at("disable_auto_rotate").get<bool>(); }
private:
    Paths& paths_;
    Json fleet_ = newFleet();
    std::string path_, selected_, serial_, status_;
    bool dirty_ = false, legacy_ = false, hide_ = false, failed_ = false;
    void remember();
    void open();
    void save(bool as);
    void editValues(Json& values, bool overrides);
    void addSerial(const std::string& serial);
};
}
