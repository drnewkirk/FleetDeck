#include "ui/FleetView.hpp"
#include "ui/InstallationView.hpp"
#include <imgui.h>
#include <nfd.h>
#include <algorithm>
#include <array>
#include <system_error>

namespace fleetdeck {
namespace {
bool field(const char* label, Json& v, const char* key, std::size_t limit, bool hidden=false) {
    std::vector<char> buf(limit + 1, 0);
    auto s = v.at(key).get<std::string>();
    setInput(buf.data(),buf.size(),s);
    ImGui::TextUnformatted(label);
    ImGui::SetNextItemWidth(-1);
    if (ImGui::InputText((std::string("##")+key).c_str(),buf.data(),buf.size(),
                         hidden ? ImGuiInputTextFlags_Password : ImGuiInputTextFlags_None)) {
        v[key] = std::string(buf.data());
        return true;
    }
    return false;
}
bool saveDialog(std::string& path, std::string& error) {
    error.clear();
    if (NFD_Init() != NFD_OKAY) {
        error="Unable to open save dialog."; return false;
    }
    nfdu8char_t* chosen=nullptr;
    nfdu8filteritem_t filters[] = {{"JSON files","json"}};
    auto dir=pathText(textPath(path).parent_path());
    const auto res=NFD_SaveDialogU8(&chosen,filters,1,dir.empty()?nullptr:dir.c_str(),"fleet.json");
    if (res == NFD_OKAY) { path=chosen; NFD_FreePathU8(chosen); }
    else if (res == NFD_ERROR) error="Unable to open save dialog.";
    NFD_Quit();
    return res == NFD_OKAY;
}
}

FleetView::FleetView(Paths& paths) : paths_(paths) {
    auto settings=settingsFile();
    if (settings.empty()) return;
    auto file=paths_.fleetProfile.empty() ? settings.parent_path()/"fleet.json" : textPath(paths_.fleetProfile);
    path_=pathText(file);
    std::error_code ec;
    if (fs::exists(file,ec)) {
        failed_=!loadFleet(file,fleet_,legacy_,status_);
        if (!failed_) status_="Fleet configuration loaded.";
        else path_.clear();
    }
}

void FleetView::remember() {
    paths_.fleetProfile=path_;
    std::string error;
    if (!savePaths(settingsFile(),paths_,error)) {
        status_ += " Unable to remember file location.";
        failed_=true;
    }
}

void FleetView::open() {
    std::string path=path_, error;
    if (!browseFile(path,"JSON files","json",error)) {
        if (!error.empty()) { status_=error; failed_=true; }
        return;
    }
    Json loaded; bool old=false;
    if (!loadFleet(textPath(path),loaded,old,error)) {
        status_=error; failed_=true; return;
    }
    fleet_=std::move(loaded); legacy_=old; path_=path;
    selected_.clear(); dirty_=false; failed_=false;
    status_=old ? "Version 2 imported. Save As to a new file to keep the Python profile intact." : "Fleet configuration loaded.";
    remember();
}

void FleetView::save(bool as) {
    auto errors=validateFleet(fleet_);
    if (!errors.empty()) { status_=errors.front(); failed_=true; return; }
    std::string path=path_, error;
    if (as || legacy_ || path.empty()) {
        if (!saveDialog(path,error)) {
            if (!error.empty()) { status_=error; failed_=true; }
            return;
        }
    } else if (auto root=settingsFile(); !root.empty() &&
               textPath(path)==root.parent_path()/"fleet.json") {
        std::error_code ec;
        fs::create_directories(root.parent_path(),ec);
        if (ec) { status_="Unable to create user configuration directory."; failed_=true; return; }
    }
    // Protect any existing legacy file, including a Save As selection.
    std::error_code ec;
    if (fs::exists(textPath(path),ec)) {
        Json existing; bool old=false; std::string ignored;
        if (!loadFleet(textPath(path),existing,old,ignored) || old) {
            status_="Destination is not a valid FleetDeck v3 profile. Choose a new filename.";
            failed_=true; return;
        }
    }
    if (!saveFleet(textPath(path),fleet_,error)) {
        status_=error; failed_=true; return;
    }
    path_=path; legacy_=false; dirty_=false; failed_=false;
    status_="Fleet configuration saved.";
    remember();
}

void FleetView::addSerial(const std::string& serial) {
    if (!validSerial(serial)) {
        status_="Enter the hardware serial, not a wireless IP address or pairing endpoint.";
        failed_=true; return;
    }
    auto& list=fleet_["devices"];
    if (!list.contains(serial)) { list[serial]=Json::object(); dirty_=true; }
    selected_=serial;
    serial_.clear();
    failed_=false; status_.clear();
}

void FleetView::editValues(Json& values, bool overrides) {
    auto edit=[&](const char* label, const char* key, std::size_t limit, bool secret=false) {
        ImGui::PushID(key);
        if (overrides) {
            bool enabled=values.contains(key);
            if (ImGui::Checkbox("Override",&enabled)) {
                if (enabled) values[key]=fleet_[key];
                else values.erase(key);
                dirty_=true;
            }
            ImGui::SameLine();
            if (!enabled) {
                ImGui::TextDisabled("%s (inherits fleet default)",label);
                ImGui::PopID();
                return;
            }
        }
        if (field(label,values,key,limit,secret && hide_)) dirty_=true;
        ImGui::PopID();
    };
    edit("Workstation display name","operations_label",32);
    edit("Web application URL","operations_url",2048);
    edit("Administrator PIN (six digits)","admin_pin",6,true);
    edit("Emergency escape password","emergency_password",128,true);
    ImGui::Separator();
    bool showWifi=true;
    if (overrides) {
        showWifi=values.contains("wifi");
        if (ImGui::Checkbox("Override Wi-Fi settings",&showWifi)) {
            if (showWifi) values["wifi"]=fleet_["wifi"];
            else values.erase("wifi");
            dirty_=true;
        }
    }
    if (showWifi) {
        auto& w=values["wifi"];
        ImGui::TextDisabled("WPA2-Personal | Device MAC (randomization off)");
        if (field("Network SSID",w,"ssid",32)) dirty_=true;
        if (field("Wi-Fi password",w,"password",64,hide_)) dirty_=true;
    }
}

void FleetView::draw(const std::vector<Device>& devices) {
    ImGui::Spacing();
    ImGui::TextUnformatted("Fleet Configuration");
    ImGui::TextDisabled("Edit provisioning profiles. No settings are sent to tablets.");
    ImGui::TextWrapped("File: %s%s", path_.empty()?"Not saved":path_.c_str(),dirty_?"  (unsaved changes)":"");
    if (ImGui::Button("Open JSON...")) {
        if (dirty_) ImGui::OpenPopup("Discard changes?");
        else open();
    }
    ImGui::SameLine();
    if (ImGui::Button("New profile")) {
        if (dirty_) ImGui::OpenPopup("New profile?");
        else { fleet_=newFleet(); path_.clear(); selected_.clear(); legacy_=false; dirty_=true; status_.clear(); }
    }
    ImGui::SameLine();
    if (ImGui::Button("Save")) save(false);
    ImGui::SameLine();
    if (ImGui::Button("Save As...")) save(true);

    for (const char* popup : {"Discard changes?","New profile?"}) {
        if (ImGui::BeginPopupModal(popup,nullptr,ImGuiWindowFlags_AlwaysAutoResize)) {
            ImGui::TextUnformatted("Discard unsaved changes?");
            if (ImGui::Button("Discard")) {
                ImGui::CloseCurrentPopup();
                if (std::string(popup)=="Discard changes?") open();
                else { fleet_=newFleet(); path_.clear(); selected_.clear(); legacy_=false; dirty_=true; status_.clear(); }
            }
            ImGui::SameLine();
            if (ImGui::Button("Cancel")) ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
        }
    }
    if (!status_.empty())
        ImGui::TextColored(failed_?ImVec4(.98f,.39f,.39f,1):ImVec4(.29f,.87f,.50f,1),"%s",status_.c_str());
    ImGui::TextDisabled("Credentials are stored as plain text. Keep profiles private.");
    ImGui::Checkbox("Hide passwords",&hide_);
    ImGui::Separator();

    if (ImGui::BeginTabBar("fleetTabs")) {
        if (ImGui::BeginTabItem("Fleet defaults")) {
            auto& opts=fleet_["options"];
            bool wifi=opts["configure_wifi"].get<bool>();
            bool rotate=opts["disable_auto_rotate"].get<bool>();
            if (ImGui::Checkbox("Configure operational Wi-Fi",&wifi)) { opts["configure_wifi"]=wifi; dirty_=true; }
            if (ImGui::Checkbox("Disable auto-rotate",&rotate)) { opts["disable_auto_rotate"]=rotate; dirty_=true; }
            ImGui::TextDisabled("Initial kiosk mode: off. Assign printers manually.");
            editValues(fleet_,false);
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Device overrides")) {
            ImGui::TextWrapped("Overrides are keyed by physical tablet serial. Unchecked fields inherit fleet defaults.");
            std::array<char,129> serial{};
            setInput(serial.data(),serial.size(),serial_);
            ImGui::SetNextItemWidth(-90);
            if (ImGui::InputTextWithHint("##serial","Hardware serial",serial.data(),serial.size()))
                serial_=serial.data();
            ImGui::SameLine();
            if (ImGui::Button("Add")) addSerial(serial_);
            if (ImGui::BeginCombo("USB devices","Select connected tablet")) {
                for (const auto& device : devices)
                    if (device.authorized() && device.transport=="USB" && validSerial(device.serial)) {
                        if (ImGui::Selectable(device.serial.c_str())) addSerial(device.serial);
                    }
                ImGui::EndCombo();
            }
            auto& list=fleet_["devices"];
            if (ImGui::BeginCombo("Edit device",selected_.empty()?"Select a profile":selected_.c_str())) {
                for (auto it=list.begin();it!=list.end();++it)
                    if (ImGui::Selectable(it.key().c_str(),selected_==it.key())) selected_=it.key();
                ImGui::EndCombo();
            }
            if (!selected_.empty() && list.contains(selected_)) {
                if (ImGui::Button("Remove device overrides")) ImGui::OpenPopup("Remove override?");
                if (ImGui::BeginPopupModal("Remove override?",nullptr,ImGuiWindowFlags_AlwaysAutoResize)) {
                    ImGui::TextUnformatted("Restore fleet defaults for this tablet?");
                    if (ImGui::Button("Remove")) {
                        list.erase(selected_); selected_.clear(); dirty_=true;
                        ImGui::CloseCurrentPopup();
                    }
                    ImGui::SameLine();
                    if (ImGui::Button("Cancel")) ImGui::CloseCurrentPopup();
                    ImGui::EndPopup();
                }
                if (!selected_.empty()) editValues(list[selected_],true);
            }
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
    ImGui::Separator();
    if (ImGui::Button("Validate profile")) {
        auto errors=validateFleet(fleet_);
        failed_=!errors.empty();
        status_=failed_?errors.front():"Profile valid. No device changes made.";
    }
}
}
