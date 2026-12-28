#include "config/FleetConfig.hpp"
#include <algorithm>
#include <fstream>
#include <regex>
#include <set>
#include <cstdio>
#include <cstdlib>
#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#else
#include <unistd.h>
#include <sys/stat.h>
#endif

namespace fleetdeck {
namespace {
const std::set<std::string> fields{
    "operations_label", "operations_url", "admin_pin", "emergency_password", "wifi"
};
bool keys(const Json& j, const std::set<std::string>& allowed, bool exact = true) {
    if (!j.is_object() || (exact && j.size() != allowed.size())) return false;
    for (auto it = j.begin(); it != j.end(); ++it)
        if (!allowed.contains(it.key())) return false;
    return true;
}
bool text(const Json& j, const char* field, std::size_t min, std::size_t max) {
    if (!j.contains(field) || !j[field].is_string()) return false;
    const auto& s = j[field].get_ref<const std::string&>();
    return s.size() >= min && s.size() <= max &&
        std::none_of(s.begin(), s.end(), [](unsigned char c) { return c < 32 || c == 127; });
}
bool nonblank(const std::string& s) {
    return s.find_first_not_of(" \t\r\n") != std::string::npos;
}
bool wifiValid(const Json& w, bool required) {
    if (!keys(w, {"ssid","security","password","mac_randomization"}) ||
        w["security"] != "WPA2" || w["mac_randomization"] != "none" ||
        !text(w,"ssid",0,32) || !text(w,"password",0,64)) return false;
    auto ssid = w["ssid"].get<std::string>();
    auto pass = w["password"].get<std::string>();
    if (ssid.find_first_of("\"\\") != std::string::npos) return false;
    if (!required) return true;
    if (ssid.empty()) return false;
    return (pass.size() == 64 && std::regex_match(pass, std::regex("[0-9a-fA-F]{64}"))) ||
        (pass.size() >= 8 && pass.size() <= 63 &&
         std::all_of(pass.begin(),pass.end(),[](unsigned char c){return c >= 32 && c <= 126;}));
}
void validateValues(const Json& c, bool wifi, const std::string& prefix,
                    std::vector<std::string>& errors) {
    auto err = [&](const char* message){ errors.push_back(prefix + message); };
    if (!text(c,"operations_label",1,32) || !nonblank(c["operations_label"].get<std::string>()))
        err("Display name must contain 1-32 bytes, without control characters.");
    // Require an HTTP(S) host, with optional numeric port and path; no userinfo.
    if (!text(c,"operations_url",1,2048) ||
        !std::regex_match(c["operations_url"].get<std::string>(),
          std::regex(R"(https?://(\[[0-9A-Fa-f:.]+\]|[A-Za-z0-9.-]+)(:[0-9]{1,5})?([/?#][^\s]*)?)")))
        err("Enter a full HTTP(S) URL without embedded credentials.");
    if (!text(c,"admin_pin",6,6) ||
        !std::regex_match(c["admin_pin"].get<std::string>(),std::regex("[0-9]{6}")))
        err("Administrator PIN must contain six digits.");
    if (!text(c,"emergency_password",8,128) ||
        !nonblank(c["emergency_password"].get<std::string>()))
        err("Emergency password must contain 8-128 bytes, without control characters.");
    if (!c.contains("wifi") || !wifiValid(c["wifi"],wifi))
        err("Wi-Fi requires a valid SSID and WPA2 passphrase (8-63 ASCII or 64 hex digits); device MAC only. When skipped, both fields may be blank.");
}
}

Json newFleet() {
    return {{"schema_version",3},{"operations_label","Operations"},{"operations_url",""},
            {"admin_pin",""},{"emergency_password",""},
            {"wifi",{{"ssid",""},{"security","WPA2"},{"password",""},{"mac_randomization","none"}}},
            {"options",{{"configure_wifi",true},{"disable_auto_rotate",true}}},
            {"devices",Json::object()}};
}

bool validSerial(const std::string& serial) {
    return std::regex_match(serial,std::regex("[A-Za-z0-9_-]{1,128}"));
}

Json effectiveConfig(const Json& fleet, const std::string& serial) {
    Json c = fleet;
    if (fleet.at("devices").contains(serial))
        for (auto it = fleet.at("devices").at(serial).begin();
             it != fleet.at("devices").at(serial).end(); ++it)
            c[it.key()] = it.value();
    c.erase("devices");
    return c;
}

Json providerPayload(const Json& effective,const std::string& bluetoothMac) {
    return {{"schema_version",2},
            {"operations_label",effective.at("operations_label")},
            {"operations_url",effective.at("operations_url")},
            {"admin_pin",effective.at("admin_pin")},
            {"emergency_password",effective.at("emergency_password")},
            {"bluetooth_address",bluetoothMac},
            {"wifi",effective.at("options").at("configure_wifi").get<bool>() ?
                effective.at("wifi") : Json(nullptr)}};
}

std::vector<std::string> validateFleet(const Json& fleet) {
    std::vector<std::string> errors;
    auto allowed = fields;
    allowed.insert({"schema_version","options","devices"});
    if (!keys(fleet,allowed) || fleet["schema_version"] != 3 ||
        !keys(fleet["options"],{"configure_wifi","disable_auto_rotate"}) ||
        !fleet["options"]["configure_wifi"].is_boolean() ||
        !fleet["options"]["disable_auto_rotate"].is_boolean() ||
        !fleet["devices"].is_object()) return {"Unsupported FleetDeck configuration structure."};
    bool wifi = fleet["options"]["configure_wifi"].get<bool>();
    validateValues(fleet,wifi,"Fleet: ",errors);
    for (auto it = fleet["devices"].begin(); it != fleet["devices"].end(); ++it) {
        if (!validSerial(it.key()) || !keys(it.value(),fields,false)) {
            errors.push_back("Invalid device serial or override structure.");
            continue;
        }
        validateValues(effectiveConfig(fleet,it.key()),wifi,it.key()+": ",errors);
    }
    return errors;
}

bool loadFleet(const fs::path& path, Json& fleet, bool& legacy, std::string& error) {
    error.clear();
    try {
        std::error_code ec;
        auto size = fs::file_size(path,ec);
        if (ec || size > 1024*1024) { error="Unable to read fleet JSON (1 MiB maximum)."; return false; }
        std::ifstream in(path,std::ios::binary);
        if (!in) { error="Unable to open fleet JSON."; return false; }
        auto candidate = Json::parse(in);
        bool old = candidate.is_object() && candidate.value("schema_version",0) == 2;
        if (old) {
            auto allowed = fields;
            allowed.insert("schema_version");
            if (!keys(candidate,allowed)) { error="Invalid version-2 fleet structure."; return false; }
            auto converted = newFleet();
            for (auto& f : fields) converted[f] = candidate.at(f);
            candidate = std::move(converted);
        }
        auto errors = validateFleet(candidate);
        if (!errors.empty()) { error = errors.front(); return false; }
        fleet = std::move(candidate);
        legacy = old;
        return true;
    } catch (...) {
        // JSON exceptions can contain input text and must not reach the UI.
        error = "Invalid or unsupported fleet JSON.";
        return false;
    }
}

bool saveFleet(const fs::path& path, const Json& fleet, std::string& error) {
    error.clear();
    auto errors = validateFleet(fleet);
    if (!errors.empty()) { error = errors.front(); return false; }
    if (path.empty()) { error="Choose a JSON file first."; return false; }
    std::string data;
    try { data = fleet.dump(2) + "\n"; }
    catch (...) { error="Unable to encode fleet JSON."; return false; }
    if (data.size() > 1024*1024) { error="Fleet JSON exceeds 1 MiB."; return false; }
    std::error_code ec;
    auto parent = path.parent_path();
    if (parent.empty()) parent = ".";
    if (!fs::is_directory(parent,ec)) { error="Destination directory does not exist."; return false; }
#ifdef _WIN32
    // Files inherit permissions from the destination directory.
    wchar_t temp[MAX_PATH];
    if (!GetTempFileNameW(parent.c_str(), L"flt", 0, temp)) {
        error="Unable to create temporary JSON."; return false;
    }
    std::ofstream out(fs::path(temp), std::ios::binary | std::ios::trunc);
    out.write(data.data(),static_cast<std::streamsize>(data.size()));
    out.close();
    if (!out || !MoveFileExW(temp,path.c_str(),MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(temp); error="Unable to save fleet JSON."; return false;
    }
#else
    auto name = (parent / ".fleetdeck-XXXXXX").string();
    std::vector<char> temp(name.begin(),name.end()); temp.push_back('\0');
    int fd = mkstemp(temp.data()); // mode 0600
    if (fd < 0) { error="Unable to create private temporary JSON."; return false; }
    bool ok = fchmod(fd, S_IRUSR | S_IWUSR) == 0;
    std::size_t done = 0;
    while (ok && done < data.size()) {
        auto n = write(fd,data.data()+done,data.size()-done);
        if (n <= 0) ok = false;
        else done += static_cast<std::size_t>(n);
    }
    if (ok) ok = fsync(fd) == 0;
    if (close(fd) != 0) ok = false;
    if (!ok || rename(temp.data(),path.c_str()) != 0) {
        unlink(temp.data()); error="Unable to save fleet JSON."; return false;
    }
#endif
    return true;
}
}
