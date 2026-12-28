#pragma once
#include "provision/Batch.hpp"
#include "config/FleetConfig.hpp"
#include <atomic>
#include <future>
#include <mutex>
#include <set>

namespace fleetdeck {
class BatchView {
public:
    ~BatchView() { stop_=true; }
    void collect();
    bool busy() const { return worker_.valid(); }
    void draw(const std::vector<Device>& devices,const std::set<std::string>& selected,
              const Paths& paths,const Json& fleet,bool otherBusy);
private:
    struct Row {
        std::string serial;
        BatchState state=BatchState::Queued;
        std::string summary;
        std::vector<std::string> logs;
    };
    void start();
    std::mutex mutex_;
    std::vector<Row> rows_;
    std::vector<BatchJob> pending_;
    SetupOptions options_;
    bool rotationTouched_=false, import_=true, autojoin_=true, acknowledged_=false;
    std::atomic<bool> stop_=false;
    std::size_t detail_=0;
    std::string validation_;
    std::future<void> worker_;
};
}
