#include "ui/InstallationView.hpp"
#include <imgui.h>
#include <nfd.h>
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <exception>

namespace fleetdeck {

void setInput(char* target, std::size_t size, const std::string& path) {
    std::snprintf(target, size, "%s", path.c_str());
}

bool browseFile(std::string& path, const char* label, const char* extensions,
                std::string& error) {
    error.clear();
    if (NFD_Init() != NFD_OKAY) {
        error = NFD_GetError() ? NFD_GetError() : "File dialog initialization failed";
        return false;
    }
    std::error_code ec;
    auto parent = textPath(path).parent_path();
    auto directory = fs::is_directory(parent, ec) ? pathText(parent) : std::string{};
    nfdu8char_t* selected = nullptr;
    nfdu8filteritem_t filter[] = {{label, extensions}};
    auto result = NFD_OpenDialogU8(&selected, extensions ? filter : nullptr,
                                  extensions ? 1 : 0,
                                  directory.empty() ? nullptr : directory.c_str());
    bool success = result == NFD_OKAY;
    if (success) {
        path = selected;
        NFD_FreePathU8(selected);
    } else if (result == NFD_ERROR) {
        error = NFD_GetError() ? NFD_GetError() : "File dialog failed";
    }
    NFD_Quit();
    return success;
}

InstallationView::InstallationView(Paths& paths) : paths_(paths) {
    setInput(aapt_.data(), aapt_.size(), paths.aapt);
    setInput(workstation_.data(), workstation_.size(), paths.workstationApk);
    setInput(browserPrint_.data(), browserPrint_.size(), paths.browserPrintApk);
}

void InstallationView::save() {
    paths_.aapt = aapt_.data();
    paths_.workstationApk = workstation_.data();
    paths_.browserPrintApk = browserPrint_.data();
    std::string error;
    status_ = savePaths(settingsFile(), paths_, error) ? "File locations saved." : error;
}

void InstallationView::validate() {
    if (inspection_.valid()) return;
    save();
    inspected_ = false;
    std::string aapt = aapt_.data(), workstation = workstation_.data(), browser = browserPrint_.data();
    inspection_ = std::async(std::launch::async, [aapt, workstation, browser] {
        Results result;
        if (!workstation.empty()) result.workstation = inspectApk(aapt, workstation);
        if (!browser.empty()) result.browserPrint = inspectApk(aapt, browser);
        return result;
    });
}

void InstallationView::collect() {
    if (!inspection_.valid() ||
        inspection_.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
    try {
        results_ = inspection_.get();
        inspected_ = true;
    } catch (const std::exception& e) {
        status_ = e.what();
    }
}

void InstallationView::draw() {
    collect();
    const bool busy = inspection_.valid();

    ImGui::TextUnformatted("Installation Sources");
    ImGui::TextDisabled("Choose local APKs. Inspection does not install them.");
    ImGui::Spacing();

    auto pathField = [&](const char* key, const char* label, auto& input,
                         const char* filter, const char* extensions) {
        ImGui::PushID(key);
        ImGui::TextUnformatted(label);
        ImGui::SetNextItemWidth(-112);
        if (ImGui::InputText("##path", input.data(), input.size())) inspected_ = false;
        ImGui::SameLine();
        if (ImGui::Button("Browse...", ImVec2(100, 0))) {
            std::string path(input.data()), error;
            if (browseFile(path, filter, extensions, error)) {
                if (path.size() < input.size()) {
                    setInput(input.data(), input.size(), path);
                    inspected_ = false;
                    save();
                } else status_ = "Selected path exceeds the supported length.";
            } else if (!error.empty()) status_ = error;
        }
        ImGui::PopID();
    };

    auto metadata = [&](const auto& input, const ApkInfo& info, const char* expected) {
        if (!input[0]) {
            ImGui::TextDisabled("No APK selected");
        } else if (busy) {
            ImGui::TextDisabled("Inspecting...");
        } else if (!inspected_) {
            ImGui::TextDisabled("Not yet inspected");
        } else if (!info.valid()) {
            ImGui::TextColored(ImVec4(0.94f, 0.35f, 0.35f, 1), "%s", info.error.c_str());
        } else {
            const bool correct = info.packageName == expected;
            ImGui::TextColored(correct ? ImVec4(0.29f, 0.87f, 0.50f, 1) :
                                         ImVec4(0.94f, 0.35f, 0.35f, 1),
                               "%s", correct ? "Expected package" : "Wrong package");
            ImGui::Text("Package: %s", info.packageName.c_str());
            ImGui::Text("Version: %s (code %s)", info.versionName.c_str(),
                        info.versionCode.c_str());
        }
        ImGui::Spacing();
    };

    ImGui::BeginDisabled(busy);
#ifdef _WIN32
    pathField("aapt", "Android APK inspection tool (aapt / aapt2)", aapt_, "Executables", "exe");
#else
    pathField("aapt", "Android APK inspection tool (aapt / aapt2)", aapt_, nullptr, nullptr);
#endif
    if (ImGui::SmallButton("Auto-detect tool")) {
        auto found = findAapt(paths_.adb);
        if (found.size() < aapt_.size()) {
            setInput(aapt_.data(), aapt_.size(), found);
            inspected_ = false;
            save();
        } else status_ = "Detected path exceeds the supported length.";
    }

    ImGui::Separator();
    pathField("workstation", "Operations Workstation APK", workstation_, "Android packages", "apk");
    metadata(workstation_, results_.workstation, WorkstationPackage);
    ImGui::Separator();
    pathField("browser", "Zebra Browser Print APK", browserPrint_, "Android packages", "apk");
    metadata(browserPrint_, results_.browserPrint, BrowserPrintPackage);
    ImGui::Separator();
    if (ImGui::Button("Save paths")) save();
    ImGui::SameLine();
    if (ImGui::Button("Inspect APKs")) validate();
    ImGui::EndDisabled();
    if (!status_.empty()) ImGui::TextWrapped("%s", status_.c_str());
    ImGui::TextDisabled("Package inspection is not signature verification.");
}

void configureFont() {
    auto& io = ImGui::GetIO();
    const char* candidates[] = {
#ifdef _WIN32
        "C:/Windows/Fonts/segoeui.ttf",
#else
        "/usr/share/fonts/google-noto/NotoSans-Regular.ttf",
        "/usr/share/fonts/dejavu-sans-fonts/DejaVuSans.ttf",
        "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
        "/usr/share/fonts/liberation-sans/LiberationSans-Regular.ttf",
#endif
    };
    for (const char* candidate : candidates) {
        std::error_code ec;
        if (fs::is_regular_file(candidate, ec) && io.Fonts->AddFontFromFileTTF(candidate, 17.0f)) return;
    }
    ImFontConfig config;
    config.SizePixels = 16.0f;
    io.Fonts->AddFontDefault(&config);
}
}
