#include "config/Paths.hpp"
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <vector>

namespace fleetdeck {
namespace {

fs::path envPath(const char* name) {
#ifdef _WIN32
    std::wstring wide;
    while (*name) wide += static_cast<wchar_t>(*name++);
    const wchar_t* value = _wgetenv(wide.c_str());
#else
    const char* value = std::getenv(name);
#endif
    return value ? fs::path(value) : fs::path{};
}

bool regular(const fs::path& path) {
    std::error_code ec;
    return !path.empty() && fs::is_regular_file(path, ec);
}

std::vector<fs::path> sdkRoots() {
    std::vector<fs::path> result;
    for (const char* name : {"ANDROID_HOME", "ANDROID_SDK_ROOT"}) {
        auto dir = envPath(name);
        if (!dir.empty()) result.push_back(dir);
    }
#ifdef _WIN32
    if (auto dir = envPath("LOCALAPPDATA"); !dir.empty())
        result.push_back(dir / "Android" / "Sdk");
#else
    if (auto dir = envPath("HOME"); !dir.empty())
        result.push_back(dir / "Android" / "Sdk");
#endif
    return result;
}

#ifdef _WIN32
constexpr const char* AdbName = "adb.exe";
constexpr const char* AaptName = "aapt.exe";
constexpr const char* Aapt2Name = "aapt2.exe";
constexpr char PathDelimiter = ';';
#else
constexpr const char* AdbName = "adb";
constexpr const char* AaptName = "aapt";
constexpr const char* Aapt2Name = "aapt2";
constexpr char PathDelimiter = ':';
#endif

std::string findOnPath(const char* name) {
    std::istringstream paths(pathText(envPath("PATH")));
    std::string entry;
    while (std::getline(paths, entry, PathDelimiter)) {
        if (entry.empty()) continue;
        auto candidate = textPath(entry) / name;
        if (regular(candidate)) return pathText(candidate);
    }
    return {};
}

// Build-tools releases are named by numeric version. Compare numbers rather
// than sorting strings, which would put 9.x above 36.x.
std::vector<int> version(const fs::path& dir) {
    std::vector<int> result;
    std::istringstream fields(pathText(dir.filename()));
    std::string field;
    while (std::getline(fields, field, '.')) {
        if (field.empty() || !std::all_of(field.begin(), field.end(), [](unsigned char c) {
            return std::isdigit(c);
        })) return {};
        try { result.push_back(std::stoi(field)); }
        catch (...) { return {}; }
    }
    return result;
}
}

std::string pathText(const fs::path& path) {
    auto utf8 = path.u8string();
    return std::string(utf8.begin(), utf8.end());
}
fs::path textPath(const std::string& value) {
    return fs::path(std::u8string(value.begin(), value.end()));
}

fs::path settingsFile() {
#ifdef _WIN32
    auto root = envPath("LOCALAPPDATA");
#else
    auto root = envPath("XDG_CONFIG_HOME");
    if (root.empty()) {
        auto home = envPath("HOME");
        if (!home.empty()) root = home / ".config";
    }
#endif
    if (root.empty()) return {};
    return root / "FleetDeck" / "paths.conf";
}

Paths loadPaths(const fs::path& path) {
    Paths settings;
    std::ifstream in(path);
    std::string key, value;
    while (in >> key >> std::quoted(value)) {
        if (key == "adb") settings.adb = value;
        else if (key == "aapt") settings.aapt = value;
        else if (key == "workstation") settings.workstationApk = value;
        else if (key == "browserPrint") settings.browserPrintApk = value;
        else if (key == "fleetProfile") settings.fleetProfile = value;
    }
    if (settings.adb.empty()) settings.adb = findAdb();
    if (settings.aapt.empty()) settings.aapt = findAapt(settings.adb);
    return settings;
}

bool savePaths(const fs::path& path, const Paths& settings, std::string& error) {
    error.clear();
    if (path.empty()) { error = "No user configuration directory available."; return false; }
    std::error_code ec;
    if (!path.parent_path().empty()) fs::create_directories(path.parent_path(), ec);
    if (ec) { error = ec.message(); return false; }
    std::ofstream out(path, std::ios::trunc);
    if (!out) { error = "Unable to open local path settings."; return false; }
    out << "adb " << std::quoted(settings.adb) << '\n'
        << "aapt " << std::quoted(settings.aapt) << '\n'
        << "workstation " << std::quoted(settings.workstationApk) << '\n'
        << "browserPrint " << std::quoted(settings.browserPrintApk) << '\n'
        << "fleetProfile " << std::quoted(settings.fleetProfile) << '\n';
    out.close();
    if (!out) { error = "Unable to save local path settings."; return false; }
    return true;
}

std::string findAdb() {
    for (const auto& sdk : sdkRoots()) {
        auto candidate = sdk / "platform-tools" / AdbName;
        if (regular(candidate)) return pathText(candidate);
    }
    auto path = findOnPath(AdbName);
    return path.empty() ? AdbName : path;
}

std::string findAapt(const std::string& adb) {
    auto roots = sdkRoots();
    auto exe = textPath(adb);
    if (exe.has_parent_path() && exe.parent_path().filename() == "platform-tools")
        roots.insert(roots.begin(), exe.parent_path().parent_path());

    for (const auto& sdk : roots) {
        std::error_code ec;
        auto dir = sdk / "build-tools";
        std::vector<std::pair<std::vector<int>, fs::path>> candidates;
        for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
            auto v = version(it->path());
            if (v.empty()) continue;
            auto candidate = it->path() / AaptName;
            if (!regular(candidate)) candidate = it->path() / Aapt2Name;
            if (regular(candidate)) candidates.emplace_back(v, candidate);
        }
        if (!candidates.empty()) {
            auto best = std::max_element(candidates.begin(), candidates.end(),
                [](const auto& a, const auto& b) { return a.first < b.first; });
            return pathText(best->second);
        }
    }
    auto path = findOnPath(AaptName);
    if (path.empty()) path = findOnPath(Aapt2Name);
    return path.empty() ? AaptName : path;
}
}
