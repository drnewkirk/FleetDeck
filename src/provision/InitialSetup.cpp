#include "provision/InitialSetup.hpp"
#include <algorithm>
#include <cstdlib>
#include <regex>
#include <sstream>

namespace fleetdeck {
namespace {
using namespace std::chrono_literals;
constexpr const char* OwnerComponent="com.example.workstation/.WorkstationDeviceAdmin";

std::string trim(const std::string& s) {
    auto pos=s.find_first_not_of(" \t\r\n");
    return pos==std::string::npos?"":s.substr(pos,s.find_last_not_of(" \t\r\n")-pos+1);
}
bool clean(const ProcessResult& r) {
    return r.ok() && !std::regex_search(r.output,std::regex(
        R"((^|\n)[ \t]*(Error:|Exception|java\.|SecurityException|Permission Denial|Failure|adb:))",std::regex::icase));
}
bool lineEquals(const std::string& output,const std::string& expected) {
    std::istringstream lines(output); std::string line;
    while (std::getline(lines,line)) if (trim(line)==expected) return true;
    return false;
}
std::string installError(const ProcessResult& r) {
    if (r.timedOut) return "Timed out; inspect tablet before retrying.";
    std::smatch match;
    if (std::regex_search(r.output,match,std::regex(R"(\b(INSTALL_FAILED_[A-Z0-9_]+|INSTALL_PARSE_FAILED_[A-Z0-9_]+)\b)")))
        return match[1];
    return "Installation did not report success.";
}
std::string javaExecutable() {
#ifdef _WIN32
    if (auto value=_wgetenv(L"JAVA_HOME")) {
        auto java=fs::path(value)/"bin"/"java.exe"; std::error_code ec;
        if (fs::is_regular_file(java,ec)) return pathText(java);
    }
    return "java.exe";
#else
    if (auto value=std::getenv("JAVA_HOME")) {
        auto java=fs::path(value)/"bin"/"java"; std::error_code ec;
        if (fs::is_regular_file(java,ec)) return pathText(java);
    }
    return "java";
#endif
}
}

VerifiedApk verifyInstallApk(const Paths& paths,const std::string& path,const std::string& expected,int sdk) {
    VerifiedApk a;
    a.info=inspectApk(paths.aapt,path);
    if (!a.info.valid() || a.info.packageName!=expected) {
        a.error="APK missing, unreadable or wrong package: "+expected; return a;
    }
    auto dir=textPath(paths.aapt).parent_path();
    auto jar=dir/"lib"/"apksigner.jar";
    std::error_code ec;
    ProcessResult verify;
#ifndef _WIN32
    auto tool=dir/"apksigner";
    if (fs::is_regular_file(tool,ec))
        verify=runProcess(pathText(tool),{"verify","--min-sdk-version",std::to_string(sdk),
                          "--max-sdk-version",std::to_string(sdk),"--print-certs",path},60s);
    else
#endif
    if (fs::is_regular_file(jar,ec))
        verify=runProcess(javaExecutable(),{"-jar",pathText(jar),"verify",
                          "--min-sdk-version",std::to_string(sdk),"--max-sdk-version",std::to_string(sdk),
                          "--print-certs",path},60s);
    else { a.error="apksigner not found beside AAPT. Choose an Android SDK build-tools AAPT."; return a; }
    std::smatch m;
    if (!verify.ok() || !std::regex_search(verify.output,m,std::regex(R"(certificate SHA-256 digest:[ \t]*([0-9A-Fa-f]{64})\b)"))) {
        a.error="APK signature verification failed or Java/apksigner is unavailable."; return a;
    }
    a.signer=m[1];
    return a;
}

SetupResult executeInitialSetup(const SetupRequest& req,const SetupBackend& b,const SetupLog& log) {
    SetupResult result;
    auto fail=[&](const std::string& message) {
        result.message=message;
        log("FAILED: "+message);
        return result;
    };
    auto read=[&](std::vector<std::string> args) {
        args.insert(args.begin(),"shell");
        return b.adb(args,15s);
    };
    auto write=[&](std::vector<std::string> args,std::chrono::milliseconds timeout=30s) {
        result.writesAttempted=true;
        return b.adb(args,timeout);
    };
    auto identity=[&] {
        auto r=read({"getprop","ro.serialno"});
        return clean(r) && trim(r.output)==req.device.serial;
    };
    auto ownerNow=[&] {
        auto r=read({"dpm","list-owners"});
        return clean(r)?parseOwner(r.output):Owner::Unknown;
    };
    auto installed=[&](const char* pkg) {
        auto r=read({"pm","list","packages","--user","0",pkg});
        return clean(r) && lineEquals(r.output,std::string("package:")+pkg);
    };
    auto expectedOwner=[&](Owner expected) { return identity() && ownerNow()==expected; };
    if (!req.options.any()) return fail("No setup operations selected.");
    if (!req.device.authorized() || req.device.transport!="USB") return fail("Initial setup requires one authorized USB tablet.");
    log("Running fresh device eligibility checks...");
    auto i=b.inventory();
    if (i.endpoint!=req.device.serial || i.serial!=req.device.serial ||
        !i.users || *i.users!=1 ||
        (i.eligibility!=Eligibility::Candidate && i.eligibility!=Eligibility::Resume))
        return fail("Device is not eligible for initial setup. Run inventory and inspect device status.");
    auto owner=i.owner;
    if (owner!=Owner::None && owner!=Owner::Workstation)
        return fail("Unexpected device owner.");
    if ((req.options.owner || req.options.permissions) &&
        i.workstation!=PackageState::Installed && !req.options.workstation)
        return fail("Ownership and permissions require Workstation. Select its installation first.");
    bool installWorkstation=req.options.workstation && i.workstation==PackageState::Missing;
    bool installBrowser=req.options.browserPrint && i.browserPrint==PackageState::Missing;
    VerifiedApk workstation, browser;
    if (installWorkstation) {
        log("Checking Workstation APK package and signature...");
        workstation=b.verify(req.paths.workstationApk,WorkstationPackage,i.sdk);
        if (!workstation.ok() || workstation.info.packageName!=WorkstationPackage)
            return fail(workstation.error.empty()?"Workstation APK verification failed.":workstation.error);
        log("Workstation version: "+workstation.info.versionName+" | signer SHA-256: "+workstation.signer);
    }
    if (installBrowser) {
        log("Checking Browser Print APK package and signature...");
        browser=b.verify(req.paths.browserPrintApk,BrowserPrintPackage,i.sdk);
        if (!browser.ok() || browser.info.packageName!=BrowserPrintPackage)
            return fail(browser.error.empty()?"Browser Print APK verification failed.":browser.error);
        log("Browser Print version: "+browser.info.versionName+" | signer SHA-256: "+browser.signer);
    }
    // All required APKs must be verified before any device write.
    log("Preflight passed. Starting selected operations.");
    auto install=[&](const char* package,const std::string& path,const VerifiedApk& apk)->std::string {
        if (!expectedOwner(owner)) return "Device identity or ownership changed.";
        // No replacement or downgrade. Android also enforces the expected package.
        const auto r=write({"install","-R","--user","0","--pkg",package,path},180s);
        if (!clean(r) || !lineEquals(r.output,"Success")) return installError(r);
        if (!installed(package)) return "Installed package could not be verified.";
        const auto v=read({"dumpsys","package",package});
        std::smatch m;
        if (!clean(v) || !std::regex_search(v.output,m,std::regex(R"(\bversionCode=([0-9]+)\b)")) ||
            m[1]!=apk.info.versionCode) return "Installed version code could not be verified.";
        return {};
    };
    if (req.options.workstation) {
        if (installWorkstation) {
            log("Installing Operations Workstation...");
            auto error=install(WorkstationPackage,req.paths.workstationApk,workstation);
            if (!error.empty()) return fail("Workstation: "+error);
            log("VERIFIED: Operations Workstation installed.");
        } else log("SKIPPED: Workstation already installed; existing APK and data preserved.");
    }
    if (req.options.owner) {
        if (owner==Owner::None) {
            log("Establishing Workstation device owner...");
            if (!expectedOwner(Owner::None) || !installed(WorkstationPackage))
                return fail("Owner prerequisites changed.");
            auto users=read({"pm","list","users"});
            auto accounts=read({"dumpsys","account"});
            if (!clean(users) || parseUserCount(users.output)!=1 ||
                !clean(accounts) || parseAccountCount(accounts.output)!=0)
                return fail("User or account prerequisites changed.");
            auto r=write({"shell","dpm","set-device-owner","--user","0",OwnerComponent});
            if (!clean(r) || ownerNow()!=Owner::Workstation)
                return fail("Device-owner setup not confirmed. Check inventory; Android may require fresh setup and no accounts.");
            owner=Owner::Workstation;
            log("VERIFIED: Workstation device owner.");
        } else log("SKIPPED: Workstation already owns this device.");
        // Existing release must expose the provisioning interface before continuing.
        auto status=read({"content","call","--uri","content://com.example.workstation.provisioning","--method","provisioning_status"});
        auto parsed=clean(status)?parseProvisionStatus(status.output):std::nullopt;
        if (!parsed || parsed->complete || parsed->kioskActive || parsed->kioskEnabled || parsed->managedHome)
            return fail("Provisioning interface is unavailable, already complete or kiosk is enabled. Recheck inventory.");
        log("VERIFIED: Provisioning interface accessible; kiosk disabled.");
    }
    if (req.options.browserPrint) {
        if (installBrowser) {
            log("Installing Zebra Browser Print...");
            auto error=install(BrowserPrintPackage,req.paths.browserPrintApk,browser);
            if (!error.empty()) return fail("Browser Print: "+error);
            log("VERIFIED: Zebra Browser Print installed.");
        } else log("SKIPPED: Browser Print already installed; existing APK and data preserved.");
    }
    if (req.options.permissions) {
        if (!expectedOwner(owner) || !installed(WorkstationPackage))
            return fail("Permission prerequisites changed.");
        log("Granting Workstation runtime permissions...");
        std::vector<std::string> perms{"ACCESS_COARSE_LOCATION","ACCESS_FINE_LOCATION","CAMERA"};
        if (i.sdk>=31) perms.insert(perms.end(),{"BLUETOOTH_CONNECT","BLUETOOTH_SCAN","BLUETOOTH_ADVERTISE"});
        for (const auto& p:perms) {
            if (!expectedOwner(owner)) return fail("Device identity or owner changed during permission grants.");
            auto permission="android.permission."+p;
            auto r=write({"shell","pm","grant","--user","0",WorkstationPackage,permission});
            if (!clean(r)) return fail("Permission grant failed: "+p);
            auto dump=read({"dumpsys","package",WorkstationPackage});
            std::regex state("(^|\\n)[ \\t]*android\\.permission\\."+p+": granted=true(?=[,\\s]|$)");
            if (!clean(dump) || !std::regex_search(dump.output,state))
                return fail("Permission not verified: "+p);
            log("VERIFIED: "+p);
        }
    }
    auto setting=[&](const char* space,const char* key,const char* value) {
        if (!expectedOwner(owner)) return false;
        auto r=write({"shell","settings","--user","0","put",space,key,value});
        auto check=read({"settings","--user","0","get",space,key});
        return clean(r) && clean(check) && trim(check.output)==value;
    };
    if (req.options.keyboard) {
        log("Enabling on-screen keyboard with HID...");
        if (!setting("secure","show_ime_with_hard_keyboard","1"))
            return fail("On-screen keyboard setting not verified.");
        log("VERIFIED: On-screen keyboard with HID enabled.");
    }
    if (req.options.disableRotation) {
        log("Disabling auto-rotate...");
        if (!setting("system","accelerometer_rotation","0"))
            return fail("Auto-rotate setting not verified.");
        log("VERIFIED: Auto-rotate disabled.");
    }
    result.ok=true;
    result.message="Selected initial setup steps verified. Credentials, Wi-Fi and kiosk were not configured.";
    log(result.message);
    return result;
}

SetupResult runInitialSetup(const SetupRequest& req,const SetupLog& log) {
    SetupBackend b;
    b.inventory=[&] {
        auto found=discoverDevices(req.paths.adb);
        if (found.process.ok()) for (const auto& d:found.devices)
            if (d.serial==req.device.serial && d.transport=="USB" && d.authorized())
                return inspectDevice(req.paths.adb,d);
        return Inventory{};
    };
    b.adb=[&](const std::vector<std::string>& command,std::chrono::milliseconds timeout) {
        std::vector<std::string> args{"-s",req.device.serial};
        args.insert(args.end(),command.begin(),command.end());
        return runProcess(req.paths.adb,args,timeout);
    };
    b.verify=[&](const std::string& path,const std::string& pkg,int sdk) {
        return verifyInstallApk(req.paths,path,pkg,sdk);
    };
    try { return executeInitialSetup(req,b,log); }
    catch (...) { log("FAILED: Unexpected setup error. Recheck the tablet before retrying.");
        return {false,true,"Unexpected setup error. Some steps may have completed."}; }
}
}
