#include "provision/ConfigImport.hpp"
#include <iostream>
#include <cstdlib>
#include <iterator>
#include <thread>
#include <regex>

using namespace fleetdeck;
using namespace std::chrono_literals;
void check(bool b,const char* message) {
    if (!b) { std::cerr<<"FAIL: "<<message<<'\n'; std::exit(1); }
}
ProcessResult reply(std::string output={}) {return {0,false,std::move(output),{}};}
const std::string secretFixture="private fixture \"& dollar $ spaces\\end";
std::string provider(bool complete,bool wifi,bool kiosk=false) {
    return std::string("Result: Bundle[{status=OK, complete=")+(complete?"true":"false")+
        ", pin_configured="+(complete?"true":"false")+
        ", emergency_configured="+(complete?"true":"false")+
        ", bluetooth_configured="+(complete?"true":"false")+
        ", wifi_profile="+(wifi?"true":"false")+
        ", wifi_device_mac_verified="+(wifi?"true":"false")+
        ", kiosk_active="+(kiosk?"true":"false")+", kiosk_enabled=false, managed_home=false}]";
}
int main(int argc,char** argv) {
    if (argc>1 && std::string(argv[1])=="--private-child") {
        std::string in((std::istreambuf_iterator<char>(std::cin)),{});
        std::cout<<in; std::cerr<<in;
        return in==secretFixture?0:3;
    }
    if (argc>1 && std::string(argv[1])=="--slow-child") {
        std::this_thread::sleep_for(3s);return 0;
    }
    auto pipe=runPrivateProcess(argv[0],{"--private-child"},secretFixture,3s);
    check(pipe.ok() && pipe.output.empty(),"private stdin transferred, child output discarded");
    auto slow=runPrivateProcess(argv[0],{"--slow-child"},secretFixture,100ms);
    check(slow.timedOut && slow.output.empty(),"private transfer timeout");
    check(!runPrivateProcess(argv[0],{"--private-child"},std::string(8193,'a'),1s).ok(),"payload limit");

    ImportRequest req;
    req.device={"TEST001","device","SM_X300","test","USB"};
    req.wifi=true; req.autojoin=true;
    req.payload=[](const std::string& mac){
        check(mac=="AC:12:34:56:78:90","verified hardware MAC supplied to builder");
        return secretFixture;
    };
    Inventory inv;
    inv.endpoint=inv.serial="TEST001"; inv.owner=Owner::Workstation;
    inv.eligibility=Eligibility::Resume;inv.workstation=PackageState::Installed;
    inv.browserPrint=PackageState::Installed;inv.sdk=36;inv.users=1;
    inv.bluetoothMac="AC:12:34:56:78:90"; inv.provisioning=ProvisionStatus{};
    bool complete=false, wifiVerified=true, wrongMac=false, wrongIdentity=false, autojoinFail=false;
    bool launchFail=false, kiosk=false, uncertainTransfer=false;
    int transfers=0,polls=0,autojoin=0,launches=0;
    std::string code="OK",job;
    std::vector<std::string> logs;
    ImportBackend b;
    b.inventory=[&]{return inv;};
    b.maxPolls=3; b.pause=[]{};
    b.transfer=[&](const auto& command,std::string_view body,auto) {
        ++transfers;
        check(body==secretFixture,"credentials only in stdin");
        check(command.size()==6 && command[0]=="shell" && command[1]=="-T" &&
              command[2]=="content" && command[3]=="write" && command[4]=="--uri","content write via non-PTY shell");
        check(std::regex_match(command[5],std::regex("content://com.example.workstation.provisioning/setup/[a-f0-9]{32}")),"unique job endpoint");
        job=command[5].substr(command[5].size()-32);
        return uncertainTransfer?ProcessResult{1,false,secretFixture,{}}:reply();
    };
    b.adb=[&](const std::vector<std::string>& a,auto)->ProcessResult {
        check(a[0]=="shell","only ADB shell");
        for (auto& arg:a) check(arg!=secretFixture,"no credentials in arguments");
        if (a[1]=="getprop") return reply(wrongIdentity?"WRONG":"TEST001");
        if (a[1]=="settings") return reply("AC:12:34:56:78:90");
        if (a[1]=="dpm") return reply("User 0: admin=com.example.workstation/.WorkstationDeviceAdmin,DeviceOwner");
        if (a[1]=="am") {
            check(a[2]=="start" && a[4]=="com.example.workstation/.MainActivity","launch only");
            ++launches;
            return launchFail?reply("Error: activity not found"):reply("Starting: Intent");
        }
        check(a[1]=="content" && a[2]=="call","only provider calls");
        auto method=a[6];
        if (method=="provisioning_status") return reply(provider(complete,complete && req.wifi && wifiVerified,kiosk));
        if (method=="provision_result") {
            check(a.back()==job,"receipt is for this job");
            ++polls;
            if (polls==1) return reply("Result: Bundle[{status=PENDING}]");
            if (code=="OK") complete=true;
            return reply("Result: Bundle[{status="+code+"}]");
        }
        if (method=="bluetooth_status")
            return reply(wrongMac?"Result: Bundle[{status=OK, bluetooth_address=AA:BB:CC:DD:EE:FF}]":
                "Result: Bundle[{status=OK, bluetooth_address=AC:12:34:56:78:90}]");
        if (method=="enable_provisioned_wifi") {
            check(complete && req.wifi && wifiVerified,"autojoin only after verified Wi-Fi");
            ++autojoin;
            return reply(autojoinFail?"Result: Bundle[{status=WIFI_ENABLE_FAILED}]":"Result: Bundle[{status=OK}]");
        }
        check(false,"no kiosk activation or unapproved calls");return {};
    };
    auto run=[&]{
        auto r=executeConfigImport(req,b,[&](const auto& msg){logs.push_back(msg);});
        for(auto& e:logs) check(e.find(secretFixture)==std::string::npos,"no credential echo in logs");
        return r;
    };
    auto reset=[&]{complete=false;transfers=polls=autojoin=launches=0;logs.clear();};
    auto r=run();
    check(r.ok && r.configVerified && transfers==1 && polls==2 && autojoin==1 && launches==1,"valid complete import");
    reset();req.wifi=false;req.autojoin=false;
    r=run();check(r.ok && transfers==1 && autojoin==0,"optional Wi-Fi skipped");
    reset();req.wifi=true;req.autojoin=true;code="PIN_MISMATCH";
    r=run();check(!r.ok && transfers==1 && autojoin==0 && r.message.find(code)!=std::string::npos,"existing credential mismatch");
    reset();code="OK";wifiVerified=false;
    r=run();check(!r.ok && !r.configVerified && autojoin==0,"Wi-Fi verification failure");
    reset();wifiVerified=true;wrongMac=true;
    r=run();check(!r.ok && autojoin==0,"saved MAC mismatch");
    reset();wrongMac=false;wrongIdentity=true;
    r=run();check(!r.ok && transfers==0,"target mismatch blocks transfer");
    reset();wrongIdentity=false;inv.eligibility=Eligibility::UpdateOnly;
    r=run();check(!r.ok && transfers==0,"already provisioned blocked");
    reset();inv.eligibility=Eligibility::Resume;code="UNKNOWN_JOB";
    r=run();check(!r.ok && transfers==1 && polls==3,"unconfirmed receipt not retried");
    reset();code="OK";uncertainTransfer=true;
    r=run();check(r.ok && transfers==1,"uncertain transfer accepted only with verified receipt");
    reset();uncertainTransfer=false;autojoinFail=true;
    r=run();check(!r.ok && r.configVerified && autojoin==1,"autojoin failure distinguishes saved configuration");
    reset();autojoinFail=false;kiosk=true;
    r=run();check(!r.ok && transfers==0,"kiosk transition blocks import");
    std::cout<<"FleetDeck configuration import tests passed.\n";
}
