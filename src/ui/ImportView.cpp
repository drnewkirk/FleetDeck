#include "ui/ImportView.hpp"
#include <imgui.h>
#include <algorithm>
#include <chrono>

namespace fleetdeck {
void ImportView::collect() {
    if (!work_.valid() || work_.wait_for(std::chrono::seconds(0))!=std::future_status::ready) return;
    try { result_=work_.get(); }
    catch (...) { result_=ImportResult{false,true,false,"Unexpected failure. Run inventory before retrying."}; }
}
void ImportView::draw(const std::vector<Device>& devices,const std::set<std::string>& selected,
                      const Paths& paths,const Json& fleet,bool otherBusy) {
    ImGui::Spacing();
    ImGui::TextUnformatted("Apply fleet configuration");
    ImGui::TextWrapped("Import the current fleet editor settings into an incomplete Workstation-owned USB tablet. Existing credentials must match.");
    auto it=std::find_if(devices.begin(),devices.end(),[&](const auto& d){
        return d.authorized() && d.transport=="USB" && selected.contains(d.serial);
    });
    bool one=selected.size()==1 && it!=devices.end();
    bool wifi=fleet.at("options").at("configure_wifi").get<bool>();
    if (one) {
        auto effective=effectiveConfig(fleet,it->serial);
        ImGui::Text("Target: %s",it->serial.c_str());
        ImGui::Text("Display name: %s",effective.at("operations_label").get_ref<const std::string&>().c_str());
        ImGui::TextWrapped("Web application: %s",effective.at("operations_url").get_ref<const std::string&>().c_str());
        ImGui::Text("Device overrides: %s",fleet.at("devices").contains(it->serial)?"Present":"Fleet defaults");
        if (wifi) ImGui::Text("Wi-Fi: %s (WPA2, device MAC)",effective.at("wifi").at("ssid").get_ref<const std::string&>().c_str());
        else ImGui::TextDisabled("Wi-Fi: Skip, preserve existing network settings");
    } else ImGui::TextDisabled("Select exactly one authorized USB tablet on the Devices tab.");
    ImGui::TextDisabled("Bluetooth hardware address will be read from the tablet. No credentials are displayed in this tab.");
    ImGui::BeginDisabled(busy() || !wifi);
    ImGui::Checkbox("Enable Wi-Fi autojoin after verification",&autojoin_);
    ImGui::EndDisabled();
    ImGui::TextDisabled("Kiosk remains off. Printer assignment is manual.");
    ImGui::Separator();
    ImGui::BeginDisabled(busy() || otherBusy || !one || paths.adb.empty());
    if (ImGui::Button("Review and apply")) {
        validation_.clear();
        auto errors=validateFleet(fleet);
        if (!errors.empty()) validation_=errors.front();
        else {
            auto config=effectiveConfig(fleet,it->serial);
            pendingLabel_=config.at("operations_label").get<std::string>();
            pendingUrl_=config.at("operations_url").get<std::string>();
            pendingSsid_=wifi?config.at("wifi").at("ssid").get<std::string>():"";
            ImportRequest r;
            r.device=*it; r.adb=paths.adb; r.wifi=wifi; r.autojoin=wifi && autojoin_;
            r.payload=[config=std::move(config)](const std::string& mac){
                return providerPayload(config,mac).dump();
            };
            pending_=std::move(r);
            ImGui::OpenPopup("Confirm fleet import");
        }
    }
    ImGui::EndDisabled();
    if (!validation_.empty())
        ImGui::TextColored(ImVec4(.98f,.39f,.39f,1),"%s",validation_.c_str());
    if (ImGui::BeginPopupModal("Confirm fleet import",nullptr,ImGuiWindowFlags_AlwaysAutoResize)) {
        if (pending_) {
            ImGui::Text("Tablet: %s",pending_->device.serial.c_str());
            ImGui::Text("Display name: %s",pendingLabel_.c_str());
            ImGui::TextWrapped("Web application: %s",pendingUrl_.c_str());
            ImGui::Text("Wi-Fi: %s",pending_->wifi?pendingSsid_.c_str():"Skipped");
            ImGui::Text("Enable Wi-Fi autojoin: %s",pending_->autojoin?"Yes":"No");
            ImGui::TextWrapped("The current editor values will be imported, including the PIN and emergency password. A completed configuration cannot be imported again by this operation.");
            if (ImGui::Button("Apply configuration")) {
                auto request=std::move(*pending_); pending_.reset();
                result_.reset();
                {std::lock_guard lock(mutex_);messages_.clear();}
                work_=std::async(std::launch::async,[this,request=std::move(request)] {
                    return runConfigImport(request,[this](const std::string& line){
                        std::lock_guard lock(mutex_);messages_.push_back(line);
                    });
                });
                ImGui::CloseCurrentPopup();
            }
            ImGui::SameLine();
            if (ImGui::Button("Cancel")) {pending_.reset();ImGui::CloseCurrentPopup();}
        } else ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    if (busy()) ImGui::TextColored(ImVec4(.53f,.79f,.97f,1),"Import running. Keep USB connected.");
    if (result_) {
        ImGui::PushStyleColor(ImGuiCol_Text,result_->ok?ImVec4(.29f,.87f,.50f,1):ImVec4(.98f,.39f,.39f,1));
        ImGui::TextWrapped("%s",result_->message.c_str());
        ImGui::PopStyleColor();
        if (!result_->ok) ImGui::TextWrapped("%s",result_->configVerified?
            "Configuration is saved. Do not reimport; review the remaining operation.":
            result_->transferAttempted?"Some configuration may be saved. Run inventory before retrying.":"No configuration transfer attempted.");
    }
    ImGui::TextUnformatted("Import progress");
    std::vector<std::string> entries;
    {std::lock_guard lock(mutex_); entries=messages_;}
    ImGui::SameLine();
    if (ImGui::SmallButton("Copy log")) {
        std::string safeLog;
        for (const auto& e:entries) safeLog+=e+"\n";
        ImGui::SetClipboardText(safeLog.c_str());
    }
    ImGui::BeginChild("importLog",ImVec2(0,0),true);
    for (const auto& e:entries) {
        if (e.starts_with("VERIFIED:")) ImGui::PushStyleColor(ImGuiCol_Text,ImVec4(.29f,.87f,.50f,1));
        else if (e.starts_with("FAILED:")) ImGui::PushStyleColor(ImGuiCol_Text,ImVec4(.98f,.39f,.39f,1));
        else ImGui::PushStyleColor(ImGuiCol_Text,ImGui::GetStyleColorVec4(ImGuiCol_Text));
        ImGui::TextWrapped("%s",e.c_str());
        ImGui::PopStyleColor();
    }
    if (busy() && ImGui::GetScrollY()>=ImGui::GetScrollMaxY()-5) ImGui::SetScrollHereY(1);
    ImGui::EndChild();
}
}
