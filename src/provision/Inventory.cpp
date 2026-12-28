#include "provision/Inventory.hpp"
#include "apk/ApkInfo.hpp"
#include <algorithm>
#include <cctype>
#include <regex>
#include <sstream>

namespace fleetdeck {
namespace {
std::string trim(const std::string& v) {
    const auto start = v.find_first_not_of(" \t\r\n");
    return start == std::string::npos ? std::string{} :
        v.substr(start, v.find_last_not_of(" \t\r\n") - start + 1);
}
std::optional<int> number(const std::string& raw) {
    auto s=trim(raw);
    if (!std::regex_match(s,std::regex("[0-9]{1,8}"))) return std::nullopt;
    return std::stoi(s);
}
bool clean(const ProcessResult& r) {
    if (!r.ok()) return false;
    // Some Android shell services print errors but exit successfully.
    const std::regex error(R"((^|\n)[ \t]*(Error:|Exception|SecurityException|java\.|adb:|Permission Denial|Permission denied|Unknown command|Unknown option|No such service|Can't find service|Failure))",std::regex::icase);
    return !std::regex_search(r.output,error);
}
std::optional<std::string> read(const ReadCommand& query, std::vector<std::string> args) {
    auto r = query(args);
    if (!clean(r)) return std::nullopt;
    return trim(r.output);
}
std::optional<bool> setting(const ReadCommand& query,const char* space,const char* name) {
    auto s=read(query,{"settings","get",space,name});
    if (!s || (*s!="0" && *s!="1")) return std::nullopt;
    return *s=="1";
}
PackageState getPackage(const ReadCommand& query,const char* name) {
    auto s=read(query,{"pm","list","packages","--user","0",name});
    if (!s) return PackageState::Unknown;
    if (s->empty()) return PackageState::Missing;
    std::istringstream lines(*s);
    std::string line;
    bool found=false;
    while (std::getline(lines,line)) {
        line=trim(line);
        if (line.empty()) continue;
        if (!line.starts_with("package:")) return PackageState::Unknown;
        if (line==std::string("package:")+name) found=true;
    }
    return found?PackageState::Installed:PackageState::Missing;
}
std::string getVersion(const ReadCommand& query,const char* name) {
    auto s=read(query,{"dumpsys","package",name});
    if (!s) return {};
    std::smatch m;
    // Only expose a short version identifier; do not retain raw dumps.
    if (std::regex_search(*s,m,std::regex(R"(\bversionName=([A-Za-z0-9._+\-]{1,80})(?=\s|$))"))) return m[1];
    return {};
}
void classify(Inventory& i) {
    auto set=[&](Eligibility e,const char* reason){ i.eligibility=e; i.reason=reason; };
    if (i.owner==Owner::Other) return set(Eligibility::Blocked,"Another owner or profile owner is present.");
    if (i.owner==Owner::Unknown) return set(Eligibility::Review,"Device ownership could not be verified.");
    if (i.sdk && i.sdk<30) return set(Eligibility::Blocked,"Android SDK is below the Workstation minimum (30).");
    if (!i.sdk || i.serial.empty()) return set(Eligibility::Review,"Hardware serial or Android SDK unavailable.");
    if (i.workstation==PackageState::Unknown || i.browserPrint==PackageState::Unknown)
        return set(Eligibility::Review,"Installed packages could not be verified.");
    if (i.owner==Owner::Workstation) {
        if (i.workstation!=PackageState::Installed || !i.provisioning)
            return set(Eligibility::Review,"Workstation owner is present but provisioning status is unavailable.");
        const auto& p=*i.provisioning;
        if (p.kioskActive || p.kioskEnabled || p.managedHome)
            return set(Eligibility::ExitKiosk,"Exit kiosk through the administrator menu before initial provisioning or maintenance.");
        if (p.complete)
            return set(Eligibility::UpdateOnly,"Already provisioned. Use in-place update to preserve settings.");
    }
    if (i.bluetoothMac.empty()) return set(Eligibility::Review,"Real Bluetooth address is unavailable.");
    if (i.owner==Owner::None) {
        if (i.users && *i.users!=1)
            return set(Eligibility::Blocked,"Additional Android users are present.");
        if (!i.users || !i.accounts) return set(Eligibility::Review,"Could not verify user/account prerequisites.");
        if (*i.accounts!=0)
            return set(Eligibility::Blocked,"Additional users or accounts are present. Review device-owner eligibility.");
        return set(Eligibility::Candidate,"Basic checks passed. Device-owner setup and APK compatibility still require verification.");
    }
    return set(Eligibility::Resume,"Workstation owns the tablet but setup is incomplete. Resume provisioning after review.");
}
}

Owner parseOwner(const std::string& output) {
    const auto s=trim(output);
    if (s.empty() || std::regex_match(s,std::regex(R"((no owners[.!]?|0 owners[.:]?))",std::regex::icase)))
        return Owner::None;
    std::istringstream lines(s); std::string line;
    int owners=0; bool ours=false, other=false;
    const std::regex owner(R"(^User[ \t]+([0-9]+):[ \t]+admin=([^,\s]+),[ \t]*(DeviceOwner|ProfileOwner)(?:\b.*)?$)");
    const std::regex header(R"(^[0-9]+ owners?:$)",std::regex::icase);
    while (std::getline(lines,line)) {
        line=trim(line);
        if (line.empty() || std::regex_match(line,header)) continue;
        std::smatch m;
        if (!std::regex_match(line,m,owner)) return Owner::Unknown;
        ++owners;
        if (m[1]=="0" && m[3]=="DeviceOwner" &&
            (m[2]=="com.example.workstation/.WorkstationDeviceAdmin" ||
             m[2]=="com.example.workstation/com.example.workstation.WorkstationDeviceAdmin"))
            ours=true;
        else other=true;
    }
    if (other) return Owner::Other;
    if (owners==1 && ours) return Owner::Workstation;
    return Owner::Unknown;
}

std::optional<int> parseUserCount(const std::string& output) {
    std::istringstream in(output);
    std::string line;
    bool header=false, system=false;
    int count=0;
    const std::regex user(R"(^UserInfo\{([0-9]+):[^}]*\}(?:\s.*)?$)");
    while (std::getline(in,line)) {
        line=trim(line);
        if (line.empty()) continue;
        if (line=="Users:") { header=true; continue; }
        std::smatch m;
        if (!std::regex_match(line,m,user)) return std::nullopt;
        ++count; if (m[1]=="0") system=true;
    }
    if (!header || !system || !count) return std::nullopt;
    return count;
}

std::optional<int> parseAccountCount(const std::string& output) {
    const std::regex count(R"(^Accounts:[ \t]*([0-9]{1,8})$)",std::regex::icase);
    std::istringstream in(output); std::string line;
    std::optional<int> result;
    while(std::getline(in,line)) {
        line=trim(line); std::smatch m;
        if (!std::regex_match(line,m,count)) continue;
        if (result) return std::nullopt;
        result=number(m[1]);
    }
    return result;
}

std::optional<ProvisionStatus> parseProvisionStatus(const std::string& output) {
    if (!std::regex_search(output,std::regex(R"((^|[\s,{])status=OK(?=[,}\s]|$))"))) return std::nullopt;
    ProvisionStatus p;
    const std::pair<const char*,bool*> flags[]={
        {"complete",&p.complete},{"pin_configured",&p.pin},{"emergency_configured",&p.emergency},
        {"bluetooth_configured",&p.bluetooth},{"wifi_profile",&p.wifiProfile},
        {"wifi_device_mac_verified",&p.wifiDeviceMac},{"kiosk_active",&p.kioskActive},
        {"kiosk_enabled",&p.kioskEnabled},{"managed_home",&p.managedHome}};
    for (auto [name,value]:flags) {
        std::regex pattern(std::string("(^|[\\s,{])")+name+"=(true|false)(?=[,}\\s]|$)");
        std::smatch match;
        if (!std::regex_search(output,match,pattern)) return std::nullopt;
        *value=match[2]=="true";
    }
    return p;
}

std::string normalizeBluetoothMac(const std::string& output) {
    auto s=trim(output);
    std::transform(s.begin(),s.end(),s.begin(),[](unsigned char c){return static_cast<char>(std::toupper(c));});
    if (!std::regex_match(s,std::regex("([0-9A-F]{2}:){5}[0-9A-F]{2}")) ||
        s=="00:00:00:00:00:00" || s=="02:00:00:00:00:00" || s=="FF:FF:FF:FF:FF:FF") return {};
    return s;
}

const char* ownerLabel(Owner owner) {
    switch(owner) {
        case Owner::None: return "None";
        case Owner::Workstation: return "Workstation";
        case Owner::Other: return "Other";
        default: return "Unknown";
    }
}
const char* packageLabel(PackageState state) {
    switch(state) {
        case PackageState::Missing: return "Missing";
        case PackageState::Installed: return "Installed";
        default: return "Unknown";
    }
}
const char* eligibilityLabel(Eligibility e) {
    switch(e) {
        case Eligibility::Candidate: return "New candidate";
        case Eligibility::Resume: return "Incomplete setup";
        case Eligibility::UpdateOnly: return "Already provisioned";
        case Eligibility::ExitKiosk: return "Exit kiosk first";
        case Eligibility::Blocked: return "Blocked";
        default: return "Review required";
    }
}

Inventory collectInventory(const Device& device,const ReadCommand& query) {
    Inventory i;
    i.endpoint=device.serial; i.model=device.model;
    if (!device.authorized()) { i.eligibility=Eligibility::Blocked; i.reason="ADB device is not authorized."; return i; }
    if (device.transport=="Emulator") { i.eligibility=Eligibility::Blocked; i.reason="Emulators are not provisioning targets."; return i; }
    auto sdk=read(query,{"getprop","ro.build.version.sdk"});
    if (sdk) i.sdk=number(*sdk).value_or(0);
    auto serial=read(query,{"getprop","ro.serialno"});
    if (serial && std::regex_match(*serial,std::regex("[A-Za-z0-9_-]{1,128}")) &&
        *serial!="unknown" && *serial!="null") i.serial=*serial;
    auto owner=read(query,{"dpm","list-owners"});
    if (owner) i.owner=parseOwner(*owner);
    i.workstation=getPackage(query,WorkstationPackage);
    i.browserPrint=getPackage(query,BrowserPrintPackage);
    if (i.workstation==PackageState::Installed) i.workstationVersion=getVersion(query,WorkstationPackage);
    if (i.browserPrint==PackageState::Installed) i.browserPrintVersion=getVersion(query,BrowserPrintPackage);
    auto mac=read(query,{"settings","get","secure","bluetooth_address"});
    if (mac) i.bluetoothMac=normalizeBluetoothMac(*mac);
    i.keyboard=setting(query,"secure","show_ime_with_hard_keyboard");
    i.rotation=setting(query,"system","accelerometer_rotation");
    if (auto users=read(query,{"pm","list","users"})) i.users=parseUserCount(*users);
    // No account names or service details are ever copied into Inventory.
    if (i.owner==Owner::None && i.users && *i.users==1)
        if (auto accounts=read(query,{"dumpsys","account"})) i.accounts=parseAccountCount(*accounts);
    if (i.owner==Owner::Workstation && i.workstation==PackageState::Installed) {
        auto status=read(query,{"content","call","--uri","content://com.example.workstation.provisioning","--method","provisioning_status"});
        if (status) i.provisioning=parseProvisionStatus(*status);
    }
    classify(i);
    if (i.bluetoothMac.empty()) i.warnings.emplace_back("Bluetooth address unavailable.");
    if (i.keyboard!=true) i.warnings.emplace_back("On-screen keyboard with HID is not verified enabled.");
    if (i.rotation!=false) i.warnings.emplace_back("Auto-rotate is not verified disabled.");
    if (i.browserPrint==PackageState::Missing) i.warnings.emplace_back("Browser Print is not installed.");
    if (i.provisioning && i.provisioning->complete &&
        (!i.provisioning->pin || !i.provisioning->emergency || !i.provisioning->bluetooth))
        i.warnings.emplace_back("Provisioned flag set, but one or more required configuration flags are false.");
    return i;
}

Inventory inspectDevice(const std::string& adb,const Device& device) {
    return collectInventory(device,[&](const std::vector<std::string>& command) {
        std::vector<std::string> args{"-s",device.serial,"shell"};
        args.insert(args.end(),command.begin(),command.end());
        return runProcess(adb,args,std::chrono::seconds(12));
    });
}
}
