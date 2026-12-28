#pragma once
#include "provision/Inventory.hpp"
#include <future>
#include <set>

namespace fleetdeck {

class InventoryView {
public:
    void collect();
    bool busy() const { return work_.valid(); }
    void draw(const std::vector<Device>& devices,const std::set<std::string>& selected,
              const std::string& adb,bool discovering);
private:
    void next();
    void checkDuplicates();
    std::vector<Device> targets_;
    std::vector<Inventory> results_;
    std::future<Inventory> work_;
    std::string adb_;
    std::size_t index_=0, detail_=0;
    bool stopping_=false, stopped_=false;
};
}
