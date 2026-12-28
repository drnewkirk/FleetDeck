#include "provision/Batch.hpp"
#include <map>

namespace fleetdeck {
const char* batchStateLabel(BatchState s) {
    switch(s) {
        case BatchState::Queued:return "Queued";
        case BatchState::Checking:return "Checking";
        case BatchState::Ready:return "Ready";
        case BatchState::Setup:return "Initial setup";
        case BatchState::Import:return "Import";
        case BatchState::Done:return "Complete";
        case BatchState::Skipped:return "Skipped";
        case BatchState::Blocked:return "Blocked";
        case BatchState::Failed:return "Failed";
        case BatchState::Stopped:return "Not run";
    }
    return "Unknown";
}
void executeBatch(const std::vector<BatchJob>& jobs,const BatchBackend& b,
                  const BatchReporter& report,const StopBatch& stop) {
    struct Check { Inventory inventory; BatchState state=BatchState::Queued; std::string reason; };
    std::vector<Check> checks(jobs.size());
    std::map<std::string,int> serials, macs, endpoints;
    auto emit=[&](std::size_t n,BatchState s,const std::string& m,bool log=false) {
        report({n,s,m,log});
    };
    for (auto& job:jobs) ++endpoints[job.setup.device.serial];

    // Inspect every selected tablet before the first device write.
    for (std::size_t n=0;n<jobs.size();++n) {
        const auto& j=jobs[n];
        auto& c=checks[n];
        auto blocked=[&](const char* reason){c.state=BatchState::Blocked;c.reason=reason;};
        if (stop()) {
            c.state=BatchState::Stopped;c.reason="Stopped during preflight.";
            continue;
        }
        emit(n,BatchState::Checking,"Checking device identity and eligibility...");
        if (!j.setup.device.authorized() || j.setup.device.transport!="USB" ||
            endpoints[j.setup.device.serial]>1 || j.setup.paths.adb.empty()) {
            blocked("Invalid or duplicate USB target.");
            continue;
        }
        if (j.import && (j.import->device.serial!=j.setup.device.serial ||
            j.import->adb!=j.setup.paths.adb || !j.import->payload ||
            (j.import->autojoin && !j.import->wifi))) {
            blocked("Configuration target or options are inconsistent.");
            continue;
        }
        if (!j.setup.options.any() && !j.import) {
            blocked("No operations selected.");continue;
        }
        try { c.inventory=b.inventory(j.setup); }
        catch (...) { blocked("Inventory failed."); continue; }
        const auto& i=c.inventory;
        if (!i.serial.empty()) ++serials[i.serial];
        if (!i.bluetoothMac.empty()) ++macs[normalizeBluetoothMac(i.bluetoothMac)];
        if (i.endpoint!=j.setup.device.serial || i.serial!=j.setup.device.serial) {
            blocked("Hardware serial could not be verified."); continue;
        }
        if (i.eligibility==Eligibility::UpdateOnly ||
            (i.owner==Owner::Workstation && i.provisioning && i.provisioning->complete)) {
            c.state=BatchState::Skipped;c.reason="Already provisioned; preserving settings.";continue;
        }
        if (i.eligibility!=Eligibility::Candidate && i.eligibility!=Eligibility::Resume) {
            blocked("Device is not eligible for initial provisioning."); continue;
        }
        if (!i.users || *i.users!=1 || i.sdk<30 || normalizeBluetoothMac(i.bluetoothMac).empty() ||
            (i.owner!=Owner::None && i.owner!=Owner::Workstation)) {
            blocked("Device prerequisites could not be verified.");continue;
        }
        if (j.import) {
            if (i.owner!=Owner::Workstation && !j.setup.options.owner) {
                blocked("Configuration import requires Workstation device ownership.");continue;
            }
            if (i.workstation!=PackageState::Installed && !j.setup.options.workstation) {
                blocked("Configuration import requires Workstation installation.");continue;
            }
            if (j.import->wifi && i.sdk<33) {
                blocked("Device-MAC Wi-Fi configuration requires API 33+.");continue;
            }
        }
        if ((j.setup.options.owner || j.setup.options.permissions) &&
            i.workstation!=PackageState::Installed && !j.setup.options.workstation) {
            blocked("Selected operations require Workstation installation.");continue;
        }
        c.state=BatchState::Ready;c.reason="Preflight passed.";
    }
    for (std::size_t n=0;n<checks.size();++n) {
        auto& c=checks[n];
        auto mac=normalizeBluetoothMac(c.inventory.bluetoothMac);
        if ((!c.inventory.serial.empty() && serials[c.inventory.serial]>1) ||
            (!mac.empty() && macs[mac]>1)) {
            c.state=BatchState::Blocked;c.reason="Duplicate hardware identity or Bluetooth address in batch.";
        }
        if (stop() && c.state==BatchState::Ready) {
            c.state=BatchState::Stopped;c.reason="Stopped before writes.";
        }
        emit(n,c.state,c.reason);
    }
    for (std::size_t n=0;n<jobs.size();++n) {
        if (checks[n].state!=BatchState::Ready) continue;
        if (stop()) {emit(n,BatchState::Stopped,"Stopped before this tablet.");continue;}
        const auto& j=jobs[n];
        auto log=[&](const std::string& line){emit(n,BatchState::Setup,line,true);};
        try {
            // Recheck against the batch snapshot; each individual engine also
            // repeats its own live eligibility and hardware-identity checks.
            auto live=b.inventory(j.setup);
            const auto& old=checks[n].inventory;
            if (live.serial!=old.serial || live.endpoint!=old.endpoint ||
                normalizeBluetoothMac(live.bluetoothMac)!=normalizeBluetoothMac(old.bluetoothMac) ||
                live.owner!=old.owner || live.eligibility!=old.eligibility) {
                emit(n,BatchState::Blocked,"Device state changed since batch preflight.");continue;
            }
            if (j.setup.options.any()) {
                emit(n,BatchState::Setup,"Running selected initial setup operations.");
                auto r=b.setup(j.setup,log);
                if (!r.ok) {
                    emit(n,BatchState::Failed,r.writesAttempted?
                        "Initial setup failed; earlier changes may remain. Review log and inventory.":
                        "Initial setup refused before writes. Review log.");
                    continue;
                }
            }
            if (j.import) {
                // Recheck hardware identity after installing apps/establishing
                // ownership. The import engine independently verifies it again.
                auto afterSetup=b.inventory(j.setup);
                if (afterSetup.serial!=old.serial || afterSetup.endpoint!=old.endpoint ||
                    normalizeBluetoothMac(afterSetup.bluetoothMac)!=normalizeBluetoothMac(old.bluetoothMac) ||
                    afterSetup.owner!=Owner::Workstation || afterSetup.eligibility!=Eligibility::Resume) {
                    emit(n,BatchState::Failed,"Post-setup identity or owner status not verified. Import not attempted.");
                    continue;
                }
                emit(n,BatchState::Import,"Applying fleet configuration.");
                auto r=b.import(*j.import,[&](const std::string& line){emit(n,BatchState::Import,line,true);});
                if (!r.ok) {
                    emit(n,BatchState::Failed,r.configVerified?
                        "Configuration saved; later verification or autojoin failed. Do not reimport.":
                        "Import failed or incomplete. Review log and inventory.");
                    continue;
                }
            }
            emit(n,BatchState::Done,j.import?"Selected provisioning steps verified; kiosk not enabled.":
                "Selected setup operations verified; configuration import not selected.");
        } catch (...) {
            emit(n,BatchState::Failed,"Unexpected device operation failure. Inspect tablet before retrying.");
        }
    }
}
void runBatch(const std::vector<BatchJob>& jobs,const BatchReporter& report,const StopBatch& stop) {
    BatchBackend b;
    b.inventory=[](const SetupRequest& r) {
        auto found=discoverDevices(r.paths.adb);
        if (found.process.ok()) for (auto& d:found.devices)
            if (d.serial==r.device.serial && d.authorized() && d.transport=="USB")
                return inspectDevice(r.paths.adb,d);
        return Inventory{};
    };
    b.setup=[](const SetupRequest& r,const SetupLog& log){return runInitialSetup(r,log);};
    b.import=[](const ImportRequest& r,const ImportLog& log){return runConfigImport(r,log);};
    executeBatch(jobs,b,report,stop);
}
}
