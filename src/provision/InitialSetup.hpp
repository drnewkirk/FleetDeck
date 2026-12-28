#pragma once
#include "provision/Inventory.hpp"
#include "config/Paths.hpp"
#include "apk/ApkInfo.hpp"
#include <functional>

namespace fleetdeck {
struct SetupOptions {
    bool workstation=true, browserPrint=true, owner=true, permissions=true,
         keyboard=true, disableRotation=true;
    bool any() const { return workstation || browserPrint || owner || permissions || keyboard || disableRotation; }
};
struct SetupRequest {
    Device device;
    Paths paths;
    SetupOptions options;
};
struct VerifiedApk {
    ApkInfo info;
    std::string signer;
    std::string error;
    bool ok() const { return error.empty() && info.valid() && !signer.empty(); }
};
struct SetupResult {
    bool ok=false;
    bool writesAttempted=false;
    std::string message;
};
using SetupLog=std::function<void(const std::string&)>;
struct SetupBackend {
    std::function<Inventory()> inventory;
    std::function<ProcessResult(const std::vector<std::string>&,std::chrono::milliseconds)> adb;
    std::function<VerifiedApk(const std::string&,const std::string&,int)> verify;
};
VerifiedApk verifyInstallApk(const Paths& paths,const std::string& path,const std::string& expected,int sdk);
SetupResult executeInitialSetup(const SetupRequest& request,const SetupBackend& backend,const SetupLog& log);
SetupResult runInitialSetup(const SetupRequest& request,const SetupLog& log);
}
