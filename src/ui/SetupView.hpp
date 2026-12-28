#pragma once
#include "provision/InitialSetup.hpp"
#include <future>
#include <mutex>
#include <set>

namespace fleetdeck {
class SetupView {
public:
    void collect();
    bool busy() const { return work_.valid(); }
    void draw(const std::vector<Device>& devices,const std::set<std::string>& selected,
              const Paths& paths,bool otherBusy,bool disableRotation);
private:
    // The worker only accesses these under the mutex. Future destroyed first.
    std::mutex mutex_;
    std::vector<std::string> messages_;
    SetupOptions options_;
    bool rotationTouched_=false;
    std::optional<SetupRequest> pending_;
    std::optional<SetupResult> result_;
    std::future<SetupResult> work_;
};
}
