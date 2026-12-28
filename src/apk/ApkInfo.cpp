#include "apk/ApkInfo.hpp"
#include "adb/Process.hpp"
#include "config/Paths.hpp"
#include <algorithm>
#include <cctype>
#include <sstream>

namespace fleetdeck {
namespace {
std::string attribute(const std::string& line, const std::string& name) {
    const auto prefix = " " + name + "='";
    auto start = line.find(prefix);
    if (start == std::string::npos) return {};
    start += prefix.size();
    auto end = line.find('\'', start);
    return end == std::string::npos ? std::string{} : line.substr(start, end - start);
}
}

ApkInfo parseBadging(const std::string& output) {
    std::istringstream lines(output);
    std::string line;
    while (std::getline(lines, line)) {
        if (!line.starts_with("package:")) continue;
        ApkInfo info;
        info.packageName = attribute(line, "name");
        info.versionName = attribute(line, "versionName");
        info.versionCode = attribute(line, "versionCode");
        if (info.packageName.empty() || info.versionCode.empty())
            info.error = "APK metadata incomplete";
        return info;
    }
    ApkInfo info;
    info.error = "APK manifest metadata not found";
    return info;
}

ApkInfo inspectApk(const std::string& aaptPath, const std::string& apkPath) {
    ApkInfo info;
    std::error_code ec;
    auto path = textPath(apkPath);
    if (!fs::is_regular_file(path, ec)) {
        info.error = "APK file not found";
        return info;
    }
    auto extension = pathText(path.extension());
    std::transform(extension.begin(), extension.end(), extension.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (extension != ".apk") { info.error = "Select a .apk file"; return info; }
    auto process = runProcess(aaptPath, {"dump", "badging", apkPath});
    if (!process.ok()) {
        info.error = process.timedOut ? "APK inspection timed out" :
            process.error.empty() ? "Could not read APK manifest (aapt returned an error)" : process.error;
        return info;
    }
    return parseBadging(process.output);
}
}
