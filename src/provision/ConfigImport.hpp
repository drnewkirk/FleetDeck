#pragma once
#include "provision/Inventory.hpp"
#include <functional>
#include <string_view>

namespace fleetdeck {

struct ImportRequest {
    Device device;
    std::string adb;
    bool wifi=false, autojoin=false;
    // Called only after a live hardware MAC is verified. Returns private JSON.
    std::function<std::string(const std::string&)> payload;
};
struct ImportResult {
    bool ok=false;
    bool transferAttempted=false;
    bool configVerified=false;
    std::string message;
};
using ImportLog=std::function<void(const std::string&)>;
struct ImportBackend {
    std::function<Inventory()> inventory;
    std::function<ProcessResult(const std::vector<std::string>&,std::chrono::milliseconds)> adb;
    std::function<ProcessResult(const std::vector<std::string>&,std::string_view,std::chrono::milliseconds)> transfer;
    std::function<void()> pause;
    // Bounds receipt polls, including tests whose pause is a no-op.
    int maxPolls=90;
};
std::string providerStatusCode(const std::string& output);
ImportResult executeConfigImport(const ImportRequest&,const ImportBackend&,const ImportLog&);
ImportResult runConfigImport(const ImportRequest&,const ImportLog&);
}
