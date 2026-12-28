#include "provision/Batch.hpp"
#include <iostream>
#include <algorithm>
#include <cstdlib>
#include <map>
#include <set>

using namespace fleetdeck;
void check(bool ok,const char* msg) {
    if(!ok){std::cerr<<"FAIL: "<<msg<<'\n';std::exit(1);}
}
int main() {
    std::vector<BatchJob> jobs;
    std::map<std::string,Inventory> inv;
    for (int n=1;n<=4;++n) {
        std::string serial="TEST00"+std::to_string(n);
        Device device{serial,"device","SM_X300","test","USB"};
        BatchJob job;
        job.setup.device=device;job.setup.paths.adb="adb";
        ImportRequest r; r.device=device;r.adb="adb";r.wifi=true;r.autojoin=true;
        r.payload=[serial](const std::string&){return serial;};
        job.import=std::move(r);jobs.push_back(std::move(job));
        Inventory i;i.endpoint=i.serial=serial;
        i.owner=Owner::None;i.eligibility=Eligibility::Candidate;i.users=1;i.accounts=0;i.sdk=36;
        i.workstation=i.browserPrint=PackageState::Missing;
        i.bluetoothMac="AC:12:34:56:78:0"+std::to_string(n);
        inv[serial]=i;
    }
    auto base=inv;
    std::vector<BatchState> states(jobs.size());
    std::vector<std::string> calls;
    std::set<std::string> inspected;
    bool stop=false,failSetup=false,stopDuringSetup=false,changeIdentity=false,stopPreflight=false;
    BatchBackend b;
    b.inventory=[&](const SetupRequest& r){
        auto serial=r.device.serial;
        inspected.insert(serial);
        if(stopPreflight && inspected.size()==1)stop=true;
        auto i=inv.at(serial);
        if(changeIdentity && inspected.size()==jobs.size() && serial=="TEST001" &&
            std::count(calls.begin(),calls.end(),"check:"+serial)>0)i.bluetoothMac="AA:AA:AA:AA:AA:AA";
        calls.push_back("check:"+serial);
        return i;
    };
    b.setup=[&](const SetupRequest& r,const SetupLog& log){
        check(inspected.size()==jobs.size(),"all-device preflight before writes");
        auto serial=r.device.serial;
        calls.push_back("setup:"+serial);log("fixture setup");
        if(failSetup && serial=="TEST002") return SetupResult{false,true,"failure"};
        auto& i=inv.at(serial);i.owner=Owner::Workstation;i.eligibility=Eligibility::Resume;
        i.workstation=PackageState::Installed;i.provisioning=ProvisionStatus{};
        if(stopDuringSetup && serial=="TEST001")stop=true;
        return SetupResult{true,true,"ok"};
    };
    b.import=[&](const ImportRequest& r,const ImportLog& log){
        check(inv.at(r.device.serial).owner==Owner::Workstation,"ownership before import");
        check(r.payload("fixture")==r.device.serial,"per-device captured configuration");
        calls.push_back("import:"+r.device.serial);log("fixture import");
        return ImportResult{true,true,true,"ok"};
    };
    auto reset=[&]{
        inv=base;calls.clear();inspected.clear();stop=false;
        std::fill(states.begin(),states.end(),BatchState::Queued);
    };
    auto run=[&]{
        executeBatch(jobs,b,[&](const BatchUpdate& u){
            if(!u.logOnly)states.at(u.index)=u.state;
        },[&]{return stop;});
    };
    auto has=[&](const std::string& call){return std::find(calls.begin(),calls.end(),call)!=calls.end();};
    failSetup=true;
    inv["TEST003"].owner=Owner::Workstation;inv["TEST003"].eligibility=Eligibility::UpdateOnly;
    inv["TEST004"].owner=Owner::Other;inv["TEST004"].eligibility=Eligibility::Blocked;
    run();
    check(states[0]==BatchState::Done && states[1]==BatchState::Failed &&
          states[2]==BatchState::Skipped && states[3]==BatchState::Blocked,"independent terminal results");
    check(!has("import:TEST002") && !has("setup:TEST003") && !has("setup:TEST004"),"no writes after failure or to ineligible devices");
    reset();failSetup=false;inv["TEST002"].bluetoothMac=inv["TEST001"].bluetoothMac;
    run();
    check(states[0]==BatchState::Blocked && states[1]==BatchState::Blocked &&
          states[2]==BatchState::Done && states[3]==BatchState::Done,"duplicate MAC blocks both; others proceed");
    reset();stopDuringSetup=true;
    run();
    check(states[0]==BatchState::Done && has("import:TEST001") &&
          states[1]==BatchState::Stopped && states[2]==BatchState::Stopped && states[3]==BatchState::Stopped,
          "stop after current device does not interrupt import");
    reset();stopDuringSetup=false;stopPreflight=true;
    run();
    check(!has("setup:TEST001") && states[0]==BatchState::Stopped &&
          states[3]==BatchState::Stopped,"stop during preflight prevents writes");
    reset();stopPreflight=false;changeIdentity=true;
    run();
    check(states[0]==BatchState::Blocked && !has("setup:TEST001") &&
          states[3]==BatchState::Done,"changed hardware identity blocked");
    reset();changeIdentity=false;
    jobs[0].setup.options.owner=false;
    run();
    check(states[0]==BatchState::Blocked && !has("setup:TEST001"),"missing ownership prerequisite blocks before writes");
    std::cout<<"FleetDeck experimental batch tests passed.\n";
}
