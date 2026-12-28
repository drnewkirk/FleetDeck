#include "ui/SetupView.hpp"
#include <imgui.h>
#include <chrono>
#include <algorithm>

namespace fleetdeck {
void SetupView::collect() {
    if (!work_.valid() || work_.wait_for(std::chrono::seconds(0))!=std::future_status::ready) return;
    try { result_=work_.get(); }
    catch (...) { result_=SetupResult{false,true,"Unexpected setup failure; inspect device before retrying."}; }
}

void SetupView::draw(const std::vector<Device>& devices,const std::set<std::string>& selected,
                     const Paths& paths,bool otherBusy,bool disableRotation) {
    ImGui::Spacing();
    ImGui::TextUnformatted("Initial setup");
    ImGui::TextWrapped("Install missing APKs and configure device ownership and selected Android settings. Existing apps and data are preserved.");
    const auto it=std::find_if(devices.begin(),devices.end(),[&](const auto& d) {
        return d.authorized() && selected.contains(d.serial) && d.transport=="USB";
    });
    bool one=selected.size()==1 && it!=devices.end();
    if (one) ImGui::Text("Target: %s  |  %s",it->serial.c_str(),it->model.c_str());
    else ImGui::TextDisabled("Select exactly one authorized USB tablet on the Devices tab.");

    if (!rotationTouched_ && !busy()) options_.disableRotation=disableRotation;
    ImGui::BeginDisabled(busy());
    ImGui::Checkbox("Install Operations Workstation (if missing)",&options_.workstation);
    ImGui::Checkbox("Install Zebra Browser Print (if missing)",&options_.browserPrint);
    ImGui::Checkbox("Establish Workstation device owner",&options_.owner);
    ImGui::Checkbox("Grant Workstation runtime permissions",&options_.permissions);
    ImGui::Checkbox("Enable on-screen keyboard with HID",&options_.keyboard);
    if (ImGui::Checkbox("Disable auto-rotate",&options_.disableRotation)) rotationTouched_=true;
    ImGui::EndDisabled();
    ImGui::TextDisabled("Not included: credential import, Wi-Fi, printer assignment or kiosk activation.");
    ImGui::Separator();
    ImGui::BeginDisabled(busy() || otherBusy || !one || !options_.any() || paths.adb.empty());
    if (ImGui::Button("Review and start")) {
        pending_=SetupRequest{*it,paths,options_};
        ImGui::OpenPopup("Confirm initial setup");
    }
    ImGui::EndDisabled();
    if (ImGui::BeginPopupModal("Confirm initial setup",nullptr,ImGuiWindowFlags_AlwaysAutoResize)) {
        if (pending_) {
            const auto& r=*pending_;
            ImGui::Text("Tablet: %s",r.device.serial.c_str());
            ImGui::TextDisabled("Run only on a tablet you intend to manage.");
            if (r.options.owner) ImGui::TextWrapped("Device ownership is persistent and may require administrative removal or a factory reset to undo.");
            if (r.options.workstation) ImGui::TextWrapped("Workstation APK (if needed): %s",r.paths.workstationApk.empty()?"Not selected":r.paths.workstationApk.c_str());
            if (r.options.browserPrint) ImGui::TextWrapped("Browser Print APK (if needed): %s",r.paths.browserPrintApk.empty()?"Not selected":r.paths.browserPrintApk.c_str());
            if (r.options.permissions) ImGui::TextUnformatted("Grant Workstation camera, location and Bluetooth permissions.");
            if (r.options.keyboard) ImGui::TextUnformatted("Enable on-screen keyboard.");
            if (r.options.disableRotation) ImGui::TextUnformatted("Disable auto-rotate.");
            ImGui::TextWrapped("Keep the tablet connected. Setup stops at the first failed check; earlier successful changes will remain.");
            if (ImGui::Button("Start initial setup")) {
                auto request=*pending_;
                pending_.reset(); result_.reset();
                { std::lock_guard lock(mutex_); messages_.clear(); }
                work_=std::async(std::launch::async,[this,request] {
                    return runInitialSetup(request,[this](const std::string& line) {
                        std::lock_guard lock(mutex_);
                        messages_.push_back(line);
                    });
                });
                ImGui::CloseCurrentPopup();
            }
            ImGui::SameLine();
            if (ImGui::Button("Cancel")) { pending_.reset(); ImGui::CloseCurrentPopup(); }
        } else ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    if (busy()) ImGui::TextColored(ImVec4(.53f,.79f,.97f,1),"Setup running. Keep USB connected.");
    if (result_) {
        auto c=result_->ok?ImVec4(.29f,.87f,.50f,1):ImVec4(.98f,.39f,.39f,1);
        ImGui::PushStyleColor(ImGuiCol_Text,c);
        ImGui::TextWrapped("%s",result_->message.c_str());
        ImGui::PopStyleColor();
        if (!result_->ok)
            ImGui::TextDisabled("%s",result_->writesAttempted?"Some operations may have completed. Run preflight again.":"No device writes were attempted.");
    }
    ImGui::TextUnformatted("Setup progress");
    std::vector<std::string> entries;
    { std::lock_guard lock(mutex_); entries=messages_; }
    ImGui::SameLine();
    if (ImGui::SmallButton("Copy log")) {
        std::string text;
        for (const auto& line:entries) text+=line+"\n";
        ImGui::SetClipboardText(text.c_str());
    }
    ImGui::BeginChild("setupLog",ImVec2(0,0),true);
    for (const auto& line:entries) {
        if (line.starts_with("VERIFIED:")) ImGui::PushStyleColor(ImGuiCol_Text,ImVec4(.29f,.87f,.50f,1));
        else if (line.starts_with("FAILED:")) ImGui::PushStyleColor(ImGuiCol_Text,ImVec4(.98f,.39f,.39f,1));
        else ImGui::PushStyleColor(ImGuiCol_Text,ImGui::GetStyleColorVec4(ImGuiCol_Text));
        ImGui::TextWrapped("%s",line.c_str());
        ImGui::PopStyleColor();
    }
    if (busy() && ImGui::GetScrollY()>=ImGui::GetScrollMaxY()-5) ImGui::SetScrollHereY(1);
    ImGui::EndChild();
}
}
