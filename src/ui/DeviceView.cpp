#include "ui/DeviceView.hpp"
#include <imgui.h>
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <exception>

namespace fleetdeck {

DeviceView::DeviceView() : paths_(loadPaths(settingsFile())), installation_(paths_), fleet_(paths_) {
    setInput(adbPath_.data(), adbPath_.size(), paths_.adb);
    refresh();
}

void DeviceView::refresh() {
    if (discovery_.valid() || setup_.busy() || import_.busy() || batch_.busy()) return;
    status_ = "Discovering ADB devices...";
    failed_ = false;
    std::string path(adbPath_.data());
    paths_.adb = path;
    discovery_ = std::async(std::launch::async, [path] { return discoverDevices(path); });
}

void DeviceView::collect() {
    if (!discovery_.valid() ||
        discovery_.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
    try {
        auto result = discovery_.get();
        console_ = result.process.output;
        if (!result.process.ok()) {
            failed_ = true;
            status_ = result.process.timedOut ? "ADB timed out" :
                result.process.error.empty() ? "ADB returned an error" : result.process.error;
            devices_.clear();
            selected_.clear();
            return;
        }
        devices_ = std::move(result.devices);
        std::erase_if(selected_, [&](const auto& serial) {
            return std::none_of(devices_.begin(), devices_.end(), [&](const Device& d) {
                return d.serial == serial && d.authorized();
            });
        });
        status_ = "ADB ready. " + std::to_string(devices_.size()) + " device(s) detected.";
        std::string error;
        if (!savePaths(settingsFile(), paths_, error)) status_ += " | " + error;
    } catch (const std::exception& e) {
        failed_ = true;
        status_ = e.what();
        devices_.clear();
        selected_.clear();
    }
}

void DeviceView::draw() {
    collect();
    inventory_.collect();
    setup_.collect();
    import_.collect();
    batch_.collect();
    ImGui::TextUnformatted("FleetDeck");
    ImGui::SameLine();
    ImGui::TextDisabled("v0.5.0");
    ImGui::Separator();
    if (ImGui::BeginTabBar("mainTabs")) {
        if (ImGui::BeginTabItem("Devices")) {
            drawDevices();
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Installation Sources")) {
            installation_.draw();
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Fleet Configuration")) {
            fleet_.draw(devices_);
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Provisioning")) {
            if (ImGui::BeginTabBar("provisioningTabs")) {
                if (ImGui::BeginTabItem("Inventory")) {
                    inventory_.draw(devices_,selected_,paths_.adb,discovery_.valid() || setup_.busy() || import_.busy() || batch_.busy());
                    ImGui::EndTabItem();
                }
                if (ImGui::BeginTabItem("Initial setup")) {
                    setup_.draw(devices_,selected_,paths_,discovery_.valid() || inventory_.busy() || import_.busy() || batch_.busy(),fleet_.disableAutoRotate());
                    ImGui::EndTabItem();
                }
                if (ImGui::BeginTabItem("Configuration import")) {
                    import_.draw(devices_,selected_,paths_,fleet_.configuration(),
                        discovery_.valid() || inventory_.busy() || setup_.busy() || batch_.busy());
                    ImGui::EndTabItem();
                }
                if (ImGui::BeginTabItem("Batch (Experimental)")) {
                    batch_.draw(devices_,selected_,paths_,fleet_.configuration(),
                        discovery_.valid() || inventory_.busy() || setup_.busy() || import_.busy());
                    ImGui::EndTabItem();
                }
                ImGui::EndTabBar();
            }
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
}

void DeviceView::drawDevices() {
    ImGui::Spacing();
    ImGui::TextUnformatted("ADB executable");
    ImGui::BeginDisabled(discovery_.valid() || setup_.busy() || import_.busy() || batch_.busy());
    ImGui::SetNextItemWidth(-250);
    ImGui::InputTextWithHint("##adb", "ADB executable path", adbPath_.data(), adbPath_.size());
    ImGui::SameLine();
    if (ImGui::Button("Refresh", ImVec2(108, 0))) refresh();
    ImGui::SameLine();
    if (ImGui::Button("Browse...", ImVec2(108, 0))) {
        std::string path(adbPath_.data()), error;
#ifdef _WIN32
        bool selected = browseFile(path, "Executables", "exe", error);
#else
        bool selected = browseFile(path, nullptr, nullptr, error);
#endif
        if (selected) {
            if (path.size() < adbPath_.size()) {
                setInput(adbPath_.data(), adbPath_.size(), path);
                refresh();
            } else { failed_ = true; status_ = "Selected path exceeds supported length."; }
        } else if (!error.empty()) { failed_ = true; status_ = error; }
    }
    if (ImGui::SmallButton("Auto-detect ADB")) {
        auto path = findAdb();
        if (path.size() < adbPath_.size()) {
            setInput(adbPath_.data(), adbPath_.size(), path);
            refresh();
        } else { failed_ = true; status_ = "Detected path exceeds supported length."; }
    }
    ImGui::EndDisabled();
    ImGui::TextColored(failed_ ? ImVec4(0.98f, 0.39f, 0.39f, 1) :
                                 ImVec4(0.53f, 0.79f, 0.97f, 1), "%s", status_.c_str());

    const auto authorized = std::count_if(devices_.begin(), devices_.end(),
                                            [](const Device& d) { return d.authorized(); });
    ImGui::Spacing();
    ImGui::Text("Detected: %zu", devices_.size());
    ImGui::SameLine();
    ImGui::Text("Authorized: %zu", static_cast<std::size_t>(authorized));
    ImGui::SameLine();
    ImGui::Text("Selected: %zu", selected_.size());
    ImGui::Spacing();

    if (ImGui::Button("Select authorized")) {
        for (const Device& d : devices_) if (d.authorized()) selected_.insert(d.serial);
    }
    ImGui::SameLine();
    if (ImGui::Button("Clear selection")) selected_.clear();

    constexpr auto flags = ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_RowBg |
                    ImGuiTableFlags_Resizable | ImGuiTableFlags_ScrollY;
    const float tableHeight = std::max(150.0f, ImGui::GetContentRegionAvail().y * 0.57f);
    if (ImGui::BeginTable("devices", 5, flags, ImVec2(0, tableHeight))) {
        ImGui::TableSetupColumn("Select", ImGuiTableColumnFlags_WidthFixed, 64);
        ImGui::TableSetupColumn("Serial", ImGuiTableColumnFlags_WidthStretch, 1.6f);
        ImGui::TableSetupColumn("Model", ImGuiTableColumnFlags_WidthStretch, 1.3f);
        ImGui::TableSetupColumn("Transport", ImGuiTableColumnFlags_WidthStretch, 0.8f);
        ImGui::TableSetupColumn("Status", ImGuiTableColumnFlags_WidthStretch, 1.0f);
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableHeadersRow();
        for (const Device& d : devices_) {
            ImGui::PushID(d.serial.c_str());
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            bool checked = selected_.contains(d.serial);
            ImGui::BeginDisabled(!d.authorized() || discovery_.valid());
            if (ImGui::Checkbox("##select", &checked)) {
                if (checked) selected_.insert(d.serial);
                else selected_.erase(d.serial);
            }
            ImGui::EndDisabled();
            ImGui::TableSetColumnIndex(1); ImGui::TextUnformatted(d.serial.c_str());
            ImGui::TableSetColumnIndex(2); ImGui::TextUnformatted(d.model.empty() ? "Unknown" : d.model.c_str());
            ImGui::TableSetColumnIndex(3); ImGui::TextUnformatted(d.transport.empty() ? "-" : d.transport.c_str());
            ImGui::TableSetColumnIndex(4);
            ImGui::TextColored(d.authorized() ? ImVec4(0.29f, 0.87f, 0.50f, 1) :
                                                 ImVec4(0.99f, 0.75f, 0.25f, 1),
                               "%s", d.authorized() ? "Authorized" : d.state.c_str());
            ImGui::PopID();
        }
        if (devices_.empty()) {
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(1);
            ImGui::TextDisabled("No devices listed");
        }
        ImGui::EndTable();
    }

    ImGui::Spacing();
    ImGui::TextUnformatted("ADB output");
    ImGui::SameLine();
    if (ImGui::SmallButton("Copy")) ImGui::SetClipboardText(console_.c_str());
    ImGui::BeginChild("console", ImVec2(0, 0), true, ImGuiWindowFlags_HorizontalScrollbar);
    ImGui::TextUnformatted(console_.empty() ? "Waiting for ADB output." : console_.c_str());
    ImGui::EndChild();
}

void applyTheme() {
    ImGui::StyleColorsDark();
    ImGuiStyle& style = ImGui::GetStyle();
    style.WindowPadding = ImVec2(20, 16);
    style.FramePadding = ImVec2(10, 8);
    style.ItemSpacing = ImVec2(10, 8);
    style.CellPadding = ImVec2(8, 7);
    style.WindowRounding = 0;
    style.FrameRounding = 5;
    style.ChildRounding = 5;
    style.ScrollbarRounding = 4;
    auto* c = style.Colors;
    c[ImGuiCol_WindowBg] = ImVec4(0.067f, 0.094f, 0.153f, 1);
    c[ImGuiCol_ChildBg] = ImVec4(0.04f, 0.06f, 0.10f, 1);
    c[ImGuiCol_FrameBg] = ImVec4(0.12f, 0.16f, 0.22f, 1);
    c[ImGuiCol_Button] = ImVec4(0.145f, 0.388f, 0.92f, 1);
    c[ImGuiCol_ButtonHovered] = ImVec4(0.23f, 0.48f, 0.98f, 1);
    c[ImGuiCol_ButtonActive] = ImVec4(0.10f, 0.30f, 0.75f, 1);
    c[ImGuiCol_TableHeaderBg] = ImVec4(0.12f, 0.16f, 0.22f, 1);
    c[ImGuiCol_TableRowBgAlt] = ImVec4(0.12f, 0.16f, 0.22f, 0.55f);
    c[ImGuiCol_Border] = ImVec4(0.22f, 0.28f, 0.36f, 1);
}

}
