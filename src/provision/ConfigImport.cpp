#include "provision/ConfigImport.hpp"
#include <algorithm>
#include <random>
#include <regex>
#include <thread>

namespace fleetdeck {
namespace {
using namespace std::chrono_literals;
constexpr const char* Uri="content://com.example.workstation.provisioning";
std::string trim(const std::string& s) {
    auto first=s.find_first_not_of(" \t\r\n");
    return first==std::string::npos?"":s.substr(first,s.find_last_not_of(" \t\r\n")-first+1);
}
bool clean(const ProcessResult& r) {
    return r.ok() && !std::regex_search(r.output,std::regex(
        R"((^|\n)[ \t]*(Error:|Exception|java\.|SecurityException|Permission Denial|Failure|adb:))",std::regex::icase));
}
std::string jobId() {
    std::random_device rd;
    const char hex[]="0123456789abcdef";
    std::string job;
    for (int n=0;n<16;++n) {
        auto byte=rd() & 255u;
        job+=hex[byte>>4]; job+=hex[byte&15];
    }
    return job;
}
// Never print an arbitrary provider response or arbitrary error message.
std::string refusal(const std::string& code) {
    if (code=="PIN_MISMATCH") return "PIN_MISMATCH: Existing PIN must match the profile.";
    if (code=="EMERGENCY_MISMATCH") return "EMERGENCY_MISMATCH: Existing escape password must match.";
    if (code=="BLUETOOTH_CONFLICT") return "BLUETOOTH_CONFLICT: Existing Bluetooth configuration differs.";
    if (code=="WIFI_MAC_NOT_VERIFIED") return "WIFI_MAC_NOT_VERIFIED: Saved hardware-MAC setting not confirmed.";
    if (code=="WIFI_EXISTING_PROFILE" || code=="WIFI_OWNED_PROFILE_NOT_FOUND")
        return code+": Inspect the existing Wi-Fi profile before retrying.";
    static const std::vector<std::string> known{
        "INVALID_CONFIG","INVALID_ADDRESS","WIFI_INVALID_CONFIG","WIFI_API_UNSUPPORTED",
        "WIFI_UNAVAILABLE","WIFI_LIST_UNAVAILABLE","WIFI_SAVE_FAILED","WIFI_ENABLE_FAILED",
        "DEVICE_OWNER_REQUIRED","EXIT_KIOSK_FIRST","ALREADY_PROVISIONED","PROVISIONING_REQUIRED",
        "PIN_SAVE_FAILED","EMERGENCY_SAVE_FAILED","SAVE_FAILED","BUSY","UNKNOWN_METHOD","UNAVAILABLE"};
    if (std::find(known.begin(),known.end(),code)!=known.end()) return code;
    return "Unrecognized provider response. Inspect inventory before retrying.";
}
}

std::string providerStatusCode(const std::string& output) {
    std::smatch m;
    if (!std::regex_search(output,m,std::regex(R"((^|[\s,{])status=([A-Z_]{1,64})(?=[,}\s]|$))"))) return {};
    return m[2];
}

ImportResult executeConfigImport(const ImportRequest& req,const ImportBackend& b,const ImportLog& log) {
    ImportResult result;
    auto fail=[&](std::string message) {
        result.message=std::move(message);
        log("FAILED: "+result.message);
        return result;
    };
    if (!req.device.authorized() || req.device.transport!="USB" || !req.payload)
        return fail("Select one authorized USB tablet and a valid fleet profile.");
    if (req.autojoin && !req.wifi) return fail("Autojoin requires Wi-Fi provisioning.");
    log("Checking target and existing provisioning state...");
    auto i=b.inventory();
    if (i.endpoint!=req.device.serial || i.serial!=req.device.serial ||
        i.owner!=Owner::Workstation || i.workstation!=PackageState::Installed ||
        i.eligibility!=Eligibility::Resume || !i.provisioning || i.provisioning->complete ||
        i.provisioning->kioskActive || i.provisioning->kioskEnabled || i.provisioning->managedHome ||
        !i.users || *i.users!=1)
        return fail("Expected an incomplete Workstation-owned tablet outside kiosk mode. Run Inventory first.");
    if (req.wifi && i.sdk<33) return fail("Device-MAC Wi-Fi provisioning requires Android SDK 33 or later.");
    auto mac=normalizeBluetoothMac(i.bluetoothMac);
    if (mac.empty()) return fail("Hardware Bluetooth address unavailable.");
    auto read=[&](std::vector<std::string> args) {
        args.insert(args.begin(),"shell");
        return b.adb(args,15s);
    };
    auto provider=[&](const char* method,const std::string& arg={}) {
        std::vector<std::string> cmd{"content","call","--uri",Uri,"--method",method};
        if (!arg.empty()) {cmd.push_back("--arg");cmd.push_back(arg);}
        return read(std::move(cmd));
    };
    auto identity=[&] {
        auto r=read({"getprop","ro.serialno"});
        auto a=read({"settings","get","secure","bluetooth_address"});
        auto o=read({"dpm","list-owners"});
        return clean(r) && trim(r.output)==req.device.serial && clean(a) &&
            normalizeBluetoothMac(a.output)==mac && clean(o) && parseOwner(o.output)==Owner::Workstation;
    };
    auto state=[&]() -> std::optional<ProvisionStatus> {
        auto r=provider("provisioning_status");
        return clean(r)?parseProvisionStatus(r.output):std::nullopt;
    };
    if (!identity()) return fail("Device identity or owner changed.");
    auto before=state();
    if (!before || before->complete || before->kioskActive || before->kioskEnabled || before->managedHome)
        return fail("Provisioning status changed. No import attempted.");

    log("Hardware identity verified; Bluetooth MAC: "+mac);
    if (before->pin || before->emergency) log("Existing credentials must match; this operation will not reset them.");
    if (i.browserPrint==PackageState::Missing) log("NOTE: Browser Print is not installed.");
    if (!req.wifi) log("Wi-Fi skipped; existing network settings will not be modified.");
    std::string payload;
    try { payload=req.payload(mac); }
    catch (...) { return fail("Unable to prepare private configuration."); }
    if (payload.empty() || payload.size()>8192) return fail("Private configuration size is invalid.");
    auto job=jobId();
    log("Sending private configuration to Workstation...");
    result.transferAttempted=true;
    auto sent=b.transfer({"shell","-T","content","write","--uri",std::string(Uri)+"/setup/"+job},payload,90s);
    // Reduce lifetime of plaintext payload; never log stdout, stderr, or argv payload.
    std::fill(payload.begin(),payload.end(),'\0'); payload.clear();
    if (!sent.ok()) log("Transfer did not confirm success. Checking the receipt; will not resend automatically.");
    log("Waiting for provisioning receipt...");
    bool received=false;
    const auto deadline=std::chrono::steady_clock::now()+90s;
    for (int attempt=0;attempt<b.maxPolls && std::chrono::steady_clock::now()<deadline;++attempt) {
        auto reply=provider("provision_result",job);
        auto code=clean(reply)?providerStatusCode(reply.output):std::string{};
        if (code=="OK") { received=true; break; }
        if (!code.empty() && code!="PENDING" && code!="UNKNOWN_JOB") return fail(refusal(code));
        if (attempt+1<b.maxPolls) b.pause();
    }
    if (!received) return fail("No confirmed provisioning receipt. Inspect inventory before retrying.");
    log("VERIFIED: Provider accepted fleet configuration.");

    if (!identity()) return fail("Device identity changed after import.");
    auto after=state();
    if (!after || !after->complete || !after->pin || !after->emergency || !after->bluetooth ||
        after->kioskActive || after->kioskEnabled || after->managedHome)
        return fail("Configuration receipt exists, but required provisioning flags are not verified.");
    if (req.wifi && (!after->wifiProfile || !after->wifiDeviceMac))
        return fail("Wi-Fi profile or device MAC is not verified.");
    auto bt=provider("bluetooth_status");
    std::smatch match;
    if (!clean(bt) || providerStatusCode(bt.output)!="OK" ||
        !std::regex_search(bt.output,match,std::regex(R"((^|[\s,{])bluetooth_address=([0-9A-Fa-f:]{17})(?=[,}\s]|$))")) ||
        normalizeBluetoothMac(match[2])!=mac)
        return fail("Saved Bluetooth address not verified.");
    result.configVerified=true;
    log("VERIFIED: PIN, emergency password and hardware Bluetooth configuration.");
    if (req.wifi) log("VERIFIED: Operational Wi-Fi profile with device MAC.");
    if (!identity()) return fail("Configuration saved, but target identity changed before launch.");
    // Recreate activity without force-stopping device owner. Do not enable kiosk.
    auto started=read({"am","start","-n","com.example.workstation/.MainActivity","-f","0x10008000"});
    if (!clean(started) || started.output.find("Starting:")==std::string::npos)
        return fail("Configuration verified; open Workstation manually and check inventory.");
    log("VERIFIED: Workstation launch requested.");

    if (req.autojoin) {
        if (!identity()) return fail("Configuration verified; target identity changed before Wi-Fi autojoin.");
        auto wifi=provider("enable_provisioned_wifi");
        auto code=clean(wifi)?providerStatusCode(wifi.output):std::string{};
        if (code!="OK") return fail("Configuration verified, but Wi-Fi autojoin failed: "+refusal(code));
        log("VERIFIED: Wi-Fi autojoin request accepted. Check actual connection on the operational network.");
    } else if (req.wifi) log("Wi-Fi autojoin deferred.");
    auto finalState=state();
    if (!finalState || !finalState->complete || finalState->kioskActive || finalState->kioskEnabled || finalState->managedHome ||
        !finalState->pin || !finalState->emergency || !finalState->bluetooth ||
        (req.wifi && (!finalState->wifiProfile || !finalState->wifiDeviceMac)))
        return fail("Final status not verified. Run inventory and inspect tablet.");
    result.ok=true;
    result.message="Fleet configuration verified. Kiosk remains disabled. Assign printer manually.";
    log(result.message);
    return result;
}

ImportResult runConfigImport(const ImportRequest& req,const ImportLog& log) {
    ImportBackend b;
    b.inventory=[&] {
        auto found=discoverDevices(req.adb);
        if (found.process.ok()) for (const auto& d:found.devices)
            if (d.serial==req.device.serial && d.authorized() && d.transport=="USB")
                return inspectDevice(req.adb,d);
        return Inventory{};
    };
    auto args=[&](const std::vector<std::string>& command) {
        std::vector<std::string> a{"-s",req.device.serial}; a.insert(a.end(),command.begin(),command.end());return a;
    };
    b.adb=[&](const auto& command,auto timeout){return runProcess(req.adb,args(command),timeout);};
    b.transfer=[&](const auto& command,std::string_view payload,auto timeout){
        return runPrivateProcess(req.adb,args(command),payload,timeout);
    };
    b.pause=[] {std::this_thread::sleep_for(1s);};
    try {return executeConfigImport(req,b,log);}
    catch (...) {log("FAILED: Unexpected import error. Inspect inventory before retrying.");
        return {false,true,false,"Unexpected import error. No automatic retry."};}
}
}
