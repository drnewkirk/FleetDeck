#include "ui/BatchView.hpp"
#include <imgui.h>
#include <algorithm>
#include <chrono>

namespace fleetdeck {
namespace {
bool terminal(BatchState s) {
    return s==BatchState::Done || s==BatchState::Skipped || s==BatchState::Blocked ||
           s==BatchState::Failed || s==BatchState::Stopped;
}
ImVec4 color(BatchState s) {
    if (s==BatchState::Done) return {.29f,.87f,.50f,1};
    if (s==BatchState::Failed || s==BatchState::Blocked) return {.98f,.39f,.39f,1};
    if (s==BatchState::Skipped || s==BatchState::Stopped) return {.99f,.75f,.25f,1};
    return {.53f,.79f,.97f,1};
}
}

void BatchView::start() {
    stop_=false;detail_=0;
    {
        std::lock_guard lock(mutex_);
        rows_.clear();
        for (const auto& j:pending_) rows_.push_back({j.setup.device.serial,BatchState::Queued,"Waiting",{}});
    }
    auto jobs=std::move(pending_);pending_.clear();
    worker_=std::async(std::launch::async,[this,jobs=std::move(jobs)]{
        try {
            runBatch(jobs,[this](const BatchUpdate& u) {
                std::lock_guard lock(mutex_);
                if (u.index>=rows_.size()) return;
                auto& r=rows_[u.index];
                if (!u.logOnly) {r.state=u.state;r.summary=u.message;}
                r.logs.push_back(u.message);
            },[this]{return stop_.load();});
        } catch (...) {
            std::lock_guard lock(mutex_);
            for(auto& r:rows_) if(!terminal(r.state)) {
                r.state=BatchState::Failed;
                r.summary="Batch interrupted. Run inventory before retrying.";
                r.logs.push_back(r.summary);
            }
        }
    });
}
void BatchView::collect() {
    if (!worker_.valid() || worker_.wait_for(std::chrono::seconds(0))!=std::future_status::ready) return;
    try {worker_.get();}
    catch (...) {validation_="Batch worker failed. Recheck all affected tablets.";}
    acknowledged_=false;
}
void BatchView::draw(const std::vector<Device>& devices,const std::set<std::string>& selected,
                     const Paths& paths,const Json& fleet,bool otherBusy) {
    ImGui::Spacing();
    ImGui::TextColored(ImVec4(.99f,.75f,.25f,1),"EXPERIMENTAL - Batch USB provisioning");
    ImGui::TextWrapped("Multi-tablet hardware testing is pending. Operations run sequentially, without automatic kiosk activation or printer assignment.");
    std::vector<Device> targets;
    for (const auto& d:devices)
        if (d.authorized() && selected.contains(d.serial) && d.transport=="USB") targets.push_back(d);
    bool eligibleSelection=!targets.empty() && targets.size()==selected.size();
    ImGui::Text("Selected: %zu | Authorized USB targets: %zu",selected.size(),targets.size());
    if (!eligibleSelection) ImGui::TextDisabled("Select authorized USB devices only.");
    bool wifi=fleet.at("options").at("configure_wifi").get<bool>();
    if (!rotationTouched_ && !busy()) options_.disableRotation=fleet.at("options").at("disable_auto_rotate").get<bool>();
    ImGui::BeginDisabled(busy());
    if (ImGui::BeginTable("batchOperations",2,ImGuiTableFlags_SizingStretchSame)) {
        ImGui::TableNextRow();ImGui::TableSetColumnIndex(0);
        ImGui::Checkbox("Install Workstation if missing",&options_.workstation);
        ImGui::TableSetColumnIndex(1);
        ImGui::Checkbox("Install Browser Print if missing",&options_.browserPrint);
        ImGui::TableNextRow();ImGui::TableSetColumnIndex(0);
        ImGui::Checkbox("Establish device owner",&options_.owner);
        ImGui::TableSetColumnIndex(1);
        ImGui::Checkbox("Grant runtime permissions",&options_.permissions);
        ImGui::TableNextRow();ImGui::TableSetColumnIndex(0);
        ImGui::Checkbox("Enable on-screen keyboard",&options_.keyboard);
        ImGui::TableSetColumnIndex(1);
        if (ImGui::Checkbox("Disable auto-rotate",&options_.disableRotation)) rotationTouched_=true;
        ImGui::TableNextRow();ImGui::TableSetColumnIndex(0);
        ImGui::Checkbox("Apply fleet configuration",&import_);
        ImGui::TableSetColumnIndex(1);
        ImGui::BeginDisabled(!import_ || !wifi);
        ImGui::Checkbox("Enable Wi-Fi autojoin",&autojoin_);
        ImGui::EndDisabled();
        ImGui::EndTable();
    }
    ImGui::TextDisabled("Operational Wi-Fi: %s",import_?(wifi?"Configure using device MAC":"Skip"):"Import disabled");
    ImGui::Checkbox("I understand batch provisioning is experimental",&acknowledged_);
    ImGui::EndDisabled();
    ImGui::BeginDisabled(busy() || otherBusy || !eligibleSelection || !acknowledged_ ||
                         (!options_.any() && !import_) || paths.adb.empty());
    if (ImGui::Button("Provision selected...")) {
        validation_.clear();
        if (import_) {
            auto errors=validateFleet(fleet);
            if (!errors.empty()) validation_=errors.front();
        }
        if (validation_.empty()) {
            pending_.clear();
            for (const auto& device:targets) {
                BatchJob job;
                job.setup={device,paths,options_};
                if (import_) {
                    auto effective=effectiveConfig(fleet,device.serial);
                    ImportRequest r;
                    r.device=device;r.adb=paths.adb;r.wifi=wifi;r.autojoin=wifi && autojoin_;
                    r.payload=[effective=std::move(effective)](const std::string& mac){
                        return providerPayload(effective,mac).dump();
                    };
                    job.import=std::move(r);
                }
                pending_.push_back(std::move(job));
            }
            ImGui::OpenPopup("Confirm experimental batch");
        }
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(!busy() || stop_.load());
    if (ImGui::Button("Stop after current tablet")) stop_=true;
    ImGui::EndDisabled();
    if (!validation_.empty()) ImGui::TextColored(ImVec4(.98f,.39f,.39f,1),"%s",validation_.c_str());
    ImGui::SetNextWindowSize(ImVec2(560,0),ImGuiCond_Appearing);
    if (ImGui::BeginPopupModal("Confirm experimental batch",nullptr,ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::Text("USB tablets selected: %zu",pending_.size());
        ImGui::TextWrapped("Review the target list. Each device is checked before any writes. Existing completed devices are skipped. A failed tablet does not stop the remaining eligible tablets.");
        if (options_.owner) ImGui::TextWrapped("Device ownership is persistent; undoing it may require administrative removal or factory reset.");
        ImGui::BeginChild("batchTargets",ImVec2(0,140),true);
        for (const auto& j:pending_) ImGui::TextUnformatted(j.setup.device.serial.c_str());
        ImGui::EndChild();
        ImGui::TextDisabled("Current editor values and selected operations are snapshotted.");
        if (ImGui::Button("Start experimental batch")) {start();ImGui::CloseCurrentPopup();}
        ImGui::SameLine();
        if (ImGui::Button("Cancel")) {pending_.clear();ImGui::CloseCurrentPopup();}
        ImGui::EndPopup();
    }
    std::vector<Row> rows;
    {std::lock_guard lock(mutex_);rows=rows_;}
    if (rows.empty()) {ImGui::TextDisabled("No batch has been run.");return;}
    std::size_t finished=0,done=0,failed=0,skipped=0;
    for (const auto& r:rows) {
        if(terminal(r.state)) ++finished;
        if(r.state==BatchState::Done) ++done;
        if(r.state==BatchState::Failed || r.state==BatchState::Blocked) ++failed;
        if(r.state==BatchState::Skipped || r.state==BatchState::Stopped) ++skipped;
    }
    auto progress=std::to_string(finished)+" / "+std::to_string(rows.size());
    ImGui::ProgressBar(static_cast<float>(finished)/rows.size(),ImVec2(-1,0),progress.c_str());
    ImGui::Text("Complete: %zu | Failed/blocked: %zu | Skipped/not run: %zu%s",
        done,failed,skipped,busy()?(stop_.load()?" | Stopping":" | Running"):"");
    auto height=std::clamp(ImGui::GetContentRegionAvail().y*.48f,100.f,220.f);
    if(ImGui::BeginTable("batchResults",3,ImGuiTableFlags_RowBg|ImGuiTableFlags_BordersInnerH|
                         ImGuiTableFlags_ScrollY|ImGuiTableFlags_Resizable,ImVec2(0,height))) {
        ImGui::TableSetupColumn("Tablet",ImGuiTableColumnFlags_WidthStretch,1);
        ImGui::TableSetupColumn("Status",ImGuiTableColumnFlags_WidthStretch,.8f);
        ImGui::TableSetupColumn("Result",ImGuiTableColumnFlags_WidthStretch,2);
        ImGui::TableSetupScrollFreeze(0,1);ImGui::TableHeadersRow();
        for(std::size_t n=0;n<rows.size();++n) {
            const auto& r=rows[n];
            ImGui::PushID(static_cast<int>(n));ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            if(ImGui::Selectable(r.serial.c_str(),n==detail_,ImGuiSelectableFlags_SpanAllColumns)) detail_=n;
            ImGui::TableSetColumnIndex(1);ImGui::TextColored(color(r.state),"%s",batchStateLabel(r.state));
            ImGui::TableSetColumnIndex(2);ImGui::TextWrapped("%s",r.summary.c_str());ImGui::PopID();
        }
        ImGui::EndTable();
    }
    if(detail_>=rows.size()) detail_=0;
    auto& r=rows[detail_];
    ImGui::Text("Log: %s",r.serial.c_str());
    ImGui::SameLine();
    if(ImGui::SmallButton("Copy log")) {
        std::string text;
        for(const auto& line:r.logs) text+=line+"\n";
        ImGui::SetClipboardText(text.c_str());
    }
    ImGui::SameLine();
    if(ImGui::SmallButton("Copy batch report")) {
        std::string text;
        for(const auto& row:rows) {
            text+=row.serial+" | "+batchStateLabel(row.state)+" | "+row.summary+"\n";
            for(const auto& line:row.logs) text+="  "+line+"\n";
        }
        ImGui::SetClipboardText(text.c_str());
    }
    ImGui::BeginChild("batchLog",ImVec2(0,0),true);
    for(const auto& line:r.logs) ImGui::TextWrapped("%s",line.c_str());
    ImGui::EndChild();
}
}
