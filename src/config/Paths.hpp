#pragma once
#include <filesystem>
#include <string>

namespace fleetdeck {
namespace fs = std::filesystem;

struct Paths {
    std::string adb;
    std::string aapt;
    std::string workstationApk;
    std::string browserPrintApk;
    std::string fleetProfile;
};

std::string pathText(const fs::path& path);
fs::path textPath(const std::string& value);
fs::path settingsFile();
Paths loadPaths(const fs::path& path);
bool savePaths(const fs::path& path, const Paths& settings, std::string& error);
std::string findAdb();
std::string findAapt(const std::string& adb);
}
