#pragma once
#include "provision/InitialSetup.hpp"
#include "provision/ConfigImport.hpp"

namespace fleetdeck {
enum class BatchState { Queued, Checking, Ready, Setup, Import, Done, Skipped, Blocked, Failed, Stopped };
struct BatchJob {
    SetupRequest setup;
    std::optional<ImportRequest> import;
};
struct BatchUpdate {
    std::size_t index=0;
    BatchState state=BatchState::Queued;
    std::string message;
    bool logOnly=false;
};
using BatchReporter=std::function<void(const BatchUpdate&)>;
using StopBatch=std::function<bool()>;
struct BatchBackend {
    std::function<Inventory(const SetupRequest&)> inventory;
    std::function<SetupResult(const SetupRequest&,const SetupLog&)> setup;
    std::function<ImportResult(const ImportRequest&,const ImportLog&)> import;
};
const char* batchStateLabel(BatchState state);
void executeBatch(const std::vector<BatchJob>& jobs,const BatchBackend& backend,
                  const BatchReporter& report,const StopBatch& stop);
void runBatch(const std::vector<BatchJob>& jobs,const BatchReporter& report,const StopBatch& stop);
}
