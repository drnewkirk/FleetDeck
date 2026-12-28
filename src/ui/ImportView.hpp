#pragma once
#include "provision/ConfigImport.hpp"
#include "config/FleetConfig.hpp"
#include <future>
#include <mutex>
#include <set>

namespace fleetdeck {
class ImportView {
public:
    void collect();
    bool busy() const { return work_.valid(); }
    void draw(const std::vector<Device>& devices,const std::set<std::string>& selected,
              const Paths& paths,const Json& fleet,bool otherBusy);
private:
    std::mutex mutex_;
    std::vector<std::string> messages_;
    bool autojoin_=true;
    std::string validation_;
    std::optional<ImportRequest> pending_;
    std::string pendingLabel_,pendingUrl_,pendingSsid_;
    std::optional<ImportResult> result_;
    std::future<ImportResult> work_;
};
}
