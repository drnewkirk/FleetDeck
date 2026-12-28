#include "ui/InventoryView.hpp"
#include <imgui.h>
#include <algorithm>
#include <chrono>
#include <map>

namespace fleetdeck {
namespace {
const char* value(const std::string& s) { return s.empty()?"Unknown":s.c_str(); }
const char* onOff(std::optional<bool> b) { return !b?"Unknown":*b?"On":"Off"; }
const char* yesNo(bool b) { return b?"Yes":"No"; }
const ImVec4 green(.29f,.87f,.50f,1), amber(.99f,.75f,.25f,1), red(.98f,.39f,.39f,1);
ImVec4 color(Eligibility e) {
    if (e==Eligibility::Candidate || e==Eligibility::UpdateOnly || e==Eligibility::Resume) return green;
    if (e==Eligibility::Blocked) return red;
    return amber;
}
std::string packageText(PackageState s,const std::string& version) {
    if (s==PackageState::Installed && !version.empty()) return version;
    return packageLabel(s);
}
}

void InventoryView::next() {
    if (stopping_ || index_>=targets_.size()) {
        stopped_=stopping_ && index_<targets_.size();
        stopping_=false;
        checkDuplicates();
        return;
    }
    auto device=targets_[index_];
    auto adb=adb_;
    work_=std::async(std::launch::async,[device,adb]{return inspectDevice(adb,device);});
}

void InventoryView::checkDuplicates() {
    std::map<std::string,int> serials,macs;
    for (const auto& r:results_) {
        if (!r.serial.empty()) ++serials[r.serial];
        if (!r.bluetoothMac.empty()) ++macs[r.bluetoothMac];
    }
    for (auto& r:results_) {
        if ((!r.serial.empty() && serials[r.serial]>1) ||
            (!r.bluetoothMac.empty() && macs[r.bluetoothMac]>1)) {
            r.eligibility=Eligibility::Blocked;
            r.reason="Duplicate hardware serial or Bluetooth address among selected connections.";
        }
    }
}

void InventoryView::collect() {
    if (!work_.valid() || work_.wait_for(std::chrono::seconds(0))!=std::future_status::ready) return;
    try { results_.push_back(work_.get()); }
    catch (...) {
        Inventory r;
        r.endpoint=targets_[index_].serial; r.model=targets_[index_].model;
        r.reason="Inventory could not be completed.";
        results_.push_back(std::move(r));
    }
    ++index_;
    checkDuplicates();
    next();
}

void InventoryView::draw(const std::vector<Device>& devices,const std::set<std::string>& selected,
                         const std::string& adb,bool discovering) {
    ImGui::Spacing();
    ImGui::TextUnformatted("Device Inventory");
    ImGui::TextDisabled("Read-only checks. No APK installation, ownership or configuration changes.");
    const bool busy=work_.valid();
    const auto count=std::count_if(devices.begin(),devices.end(),[&](const Device& d){
        return d.authorized() && selected.contains(d.serial);
    });
    ImGui::Text("Selected: %zu",static_cast<std::size_t>(count));
    ImGui::BeginDisabled(busy || discovering || count==0 || adb.empty());
    if (ImGui::Button("Run preflight")) {
        targets_.clear(); results_.clear(); adb_=adb;
        index_=detail_=0; stopping_=stopped_=false;
        for (const auto& device:devices)
            if (device.authorized() && selected.contains(device.serial)) targets_.push_back(device);
        next();
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(!busy || stopping_);
    if (ImGui::Button("Stop after current")) stopping_=true;
    ImGui::EndDisabled();

    if (!targets_.empty()) {
        const float fraction=static_cast<float>(results_.size())/static_cast<float>(targets_.size());
        auto label=std::to_string(results_.size())+" / "+std::to_string(targets_.size());
        ImGui::ProgressBar(fraction,ImVec2(-1,0),label.c_str());
        if (work_.valid() && index_<targets_.size())
            ImGui::Text("%s: %s",stopping_?"Stopping after":"Inspecting",targets_[index_].serial.c_str());
        else if (stopped_) ImGui::TextDisabled("Stopped. Remaining devices were not inspected.");
        else ImGui::TextDisabled("Inventory complete. Results are a snapshot; refresh before deployment.");
    }
    if (results_.empty()) {
        ImGui::TextDisabled("Select authorized devices on the Devices tab, then run preflight.");
        return;
    }
    int candidates=0, resume=0, existing=0, review=0;
    for (const auto& r:results_) {
        switch(r.eligibility) {
            case Eligibility::Candidate: ++candidates; break;
            case Eligibility::Resume: ++resume; break;
            case Eligibility::UpdateOnly: ++existing; break;
            default: ++review; break;
        }
    }
    ImGui::Text("New: %d   Incomplete: %d   Provisioned: %d   Review/blocked: %d",candidates,resume,existing,review);
    const float tableHeight=std::clamp(ImGui::GetContentRegionAvail().y*.40f,130.0f,280.0f);
    auto flags=ImGuiTableFlags_BordersInnerH|ImGuiTableFlags_RowBg|ImGuiTableFlags_Resizable|ImGuiTableFlags_ScrollY;
    if (ImGui::BeginTable("inventory",6,flags,ImVec2(0,tableHeight))) {
        ImGui::TableSetupColumn("Hardware serial",ImGuiTableColumnFlags_WidthStretch,1.3f);
        ImGui::TableSetupColumn("SDK",ImGuiTableColumnFlags_WidthFixed,45);
        ImGui::TableSetupColumn("Owner",ImGuiTableColumnFlags_WidthStretch,.9f);
        ImGui::TableSetupColumn("Workstation",ImGuiTableColumnFlags_WidthStretch,1.0f);
        ImGui::TableSetupColumn("Browser Print",ImGuiTableColumnFlags_WidthStretch,1.0f);
        ImGui::TableSetupColumn("Eligibility",ImGuiTableColumnFlags_WidthStretch,1.5f);
        ImGui::TableSetupScrollFreeze(0,1);
        ImGui::TableHeadersRow();
        for (std::size_t n=0;n<results_.size();++n) {
            const auto& r=results_[n];
            ImGui::PushID(static_cast<int>(n));
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            const auto& serial=r.serial.empty()?r.endpoint:r.serial;
            if (ImGui::Selectable(serial.c_str(),detail_==n,ImGuiSelectableFlags_SpanAllColumns)) detail_=n;
            ImGui::TableSetColumnIndex(1);
            if (r.sdk) ImGui::Text("%d",r.sdk); else ImGui::TextUnformatted("-");
            ImGui::TableSetColumnIndex(2); ImGui::TextUnformatted(ownerLabel(r.owner));
            ImGui::TableSetColumnIndex(3); ImGui::TextUnformatted(packageText(r.workstation,r.workstationVersion).c_str());
            ImGui::TableSetColumnIndex(4); ImGui::TextUnformatted(packageText(r.browserPrint,r.browserPrintVersion).c_str());
            ImGui::TableSetColumnIndex(5); ImGui::TextColored(color(r.eligibility),"%s",eligibilityLabel(r.eligibility));
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    auto& r=results_[detail_];
    ImGui::TextUnformatted("Selected device details");
    ImGui::BeginChild("inventoryDetails",ImVec2(0,0),true);
    ImGui::TextColored(color(r.eligibility),"%s",eligibilityLabel(r.eligibility));
    ImGui::TextWrapped("%s",r.reason.c_str());
    ImGui::Separator();
    ImGui::Text("ADB endpoint: %s",value(r.endpoint));
    ImGui::Text("Hardware serial: %s",value(r.serial));
    ImGui::Text("Model: %s",value(r.model));
    ImGui::Text("Bluetooth address: %s",value(r.bluetoothMac));
    if (r.users) ImGui::Text("Android users: %d",*r.users); else ImGui::TextUnformatted("Android users: Unknown");
    if (r.accounts) ImGui::Text("Accounts: %d",*r.accounts);
    else ImGui::TextUnformatted("Accounts: Not verified / not required for existing owner");
    ImGui::Text("On-screen keyboard with HID: %s",onOff(r.keyboard));
    ImGui::Text("Auto-rotate: %s",onOff(r.rotation));
    if (r.provisioning) {
        const auto& p=*r.provisioning;
        ImGui::Separator();
        ImGui::Text("Provisioned: %s | PIN configured: %s | Escape configured: %s",yesNo(p.complete),yesNo(p.pin),yesNo(p.emergency));
        ImGui::Text("Bluetooth configured: %s | Wi-Fi profile: %s",yesNo(p.bluetooth),yesNo(p.wifiProfile));
        ImGui::Text("Saved Wi-Fi device MAC verified: %s",yesNo(p.wifiDeviceMac));
        ImGui::Text("Kiosk active: %s | Persistent kiosk: %s | Managed Home: %s",yesNo(p.kioskActive),yesNo(p.kioskEnabled),yesNo(p.managedHome));
    } else ImGui::TextDisabled("Provisioning status: Not available");
    for (const auto& warning:r.warnings) {
        ImGui::PushStyleColor(ImGuiCol_Text,amber);
        ImGui::TextWrapped("%s",warning.c_str());
        ImGui::PopStyleColor();
    }
    ImGui::EndChild();
}
}
