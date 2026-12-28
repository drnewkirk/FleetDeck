#pragma once
#include <string>

namespace fleetdeck {
inline constexpr const char* WorkstationPackage = "com.example.workstation";
inline constexpr const char* BrowserPrintPackage = "com.zebra.browserprint";

struct ApkInfo {
    std::string packageName;
    std::string versionName;
    std::string versionCode;
    std::string error;
    [[nodiscard]] bool valid() const { return error.empty() && !packageName.empty(); }
};

ApkInfo parseBadging(const std::string& output);
ApkInfo inspectApk(const std::string& aaptPath, const std::string& apkPath);
}
