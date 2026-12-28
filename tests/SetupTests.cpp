#include "provision/InitialSetup.hpp"
#include <iostream>
#include <cstdlib>
#include <map>

using namespace fleetdeck;
void check(bool b,const char* message) {
    if (!b) { std::cerr<<"FAIL: "<<message<<"\n"; std::exit(1); }
}
ProcessResult response(std::string output={}) { return {0,false,std::move(output),{}}; }
int main() {
    SetupRequest req;
    req.device={"TEST001","device","SM_X300","test","USB"};
    req.paths.workstationApk="workstation.apk";
    req.paths.browserPrintApk="browser.apk";
    Inventory initial;
    initial.endpoint=initial.serial="TEST001";
    initial.owner=Owner::None;
    initial.sdk=36; initial.users=1; initial.accounts=0;
    initial.workstation=initial.browserPrint=PackageState::Missing;
    initial.eligibility=Eligibility::Candidate;
    bool app=false,browser=false,own=false,keyboard=false,rotate=true;
    bool signatures=true,wrongIdentity=false,failInstall=false,failGrant=false;
    int writes=0,verifies=0;
    std::vector<std::string> permissions;
    SetupBackend backend;
    backend.inventory=[&]{return initial;};
    backend.verify=[&](const std::string&,const std::string& pkg,int sdk) {
        check(sdk==36,"target SDK passed to verification");
        ++verifies;
        VerifiedApk a;
        a.info={pkg,"test-version","2",""};
        a.signer=std::string(64,'a');
        if (!signatures && pkg==BrowserPrintPackage) a.error="signature rejected";
        return a;
    };
    backend.adb=[&](const std::vector<std::string>& a,std::chrono::milliseconds) -> ProcessResult {
        check(!a.empty(),"command nonempty");
        if (a[0]=="install") {
            ++writes;
            check(verifies==2,"both signatures verified before first install");
            check(a.size()==7 && a[1]=="-R" && a[2]=="--user" && a[3]=="0" && a[4]=="--pkg","non-replacing install with expected package");
            if (failInstall) return {1,false,"Failure [INSTALL_FAILED_UPDATE_INCOMPATIBLE]",{}};
            if (a[5]==WorkstationPackage) app=true;
            else if (a[5]==BrowserPrintPackage) browser=true;
            else check(false,"unexpected package");
            return response("Performing Streamed Install\nSuccess\n");
        }
        check(a[0]=="shell","only install and ADB shell operations");
        if (a[1]=="getprop") return response(wrongIdentity?"WRONG":"TEST001");
        if (a[1]=="dpm") {
            if (a[2]=="list-owners") return response(own?"User 0: admin=com.example.workstation/.WorkstationDeviceAdmin,DeviceOwner":"");
            check(a[2]=="set-device-owner" && app,"owner after installation");
            ++writes; own=true; return response("Success");
        }
        if (a[1]=="pm" && a[2]=="list") {
            if (a[3]=="users") return response("Users:\n UserInfo{0:null:4c13} running");
            const auto& pkg=a.back();
            return response((pkg==WorkstationPackage?app:browser)?"package:"+pkg:"");
        }
        if (a[1]=="dumpsys" && a[2]=="account") return response("Accounts: 0");
        if (a[1]=="dumpsys" && a[2]=="package") {
            std::string output="versionCode=2 minSdk=30\n";
            for (const auto& p:permissions) output+="  "+p+": granted=true, flags=[]\n";
            return response(output);
        }
        if (a[1]=="content") {
            check(a.back()=="provisioning_status","only read provider status");
            return response("Result: Bundle[{status=OK, complete=false, pin_configured=false, emergency_configured=false, bluetooth_configured=false, wifi_profile=false, wifi_device_mac_verified=false, kiosk_active=false, kiosk_enabled=false, managed_home=false}]");
        }
        if (a[1]=="pm" && a[2]=="grant") {
            ++writes;
            if (failGrant) return {1,false,"Error: failed",{}};
            permissions.push_back(a.back());
            return response();
        }
        if (a[1]=="settings") {
            check(a.size()>=7 && a[2]=="--user" && a[3]=="0","explicit settings user");
            bool key=a[6]=="show_ime_with_hard_keyboard";
            check(key || a[6]=="accelerometer_rotation","only authorized settings");
            if (a[4]=="put") {
                ++writes;
                if (key) keyboard=a[7]=="1"; else rotate=a[7]=="1";
                return response();
            }
            return response((key?keyboard:rotate)?"1":"0");
        }
        check(false,"unexpected command"); return {};
    };
    auto run=[&]{return executeInitialSetup(req,backend,[](const auto&){});};
    auto reset=[&] { app=browser=own=keyboard=false; rotate=true; writes=verifies=0; permissions.clear(); };
    signatures=false;
    auto result=run();
    check(!result.ok && writes==0 && !result.writesAttempted,"bad second APK prevents all writes");
    signatures=true; reset(); wrongIdentity=true;
    result=run(); check(!result.ok && writes==0,"identity mismatch stops writes");
    wrongIdentity=false; reset(); failInstall=true;
    result=run(); check(!result.ok && writes==1 && !own && !browser,"failed install stops job");
    failInstall=false; reset();
    result=run();
    check(result.ok && app && browser && own && keyboard && !rotate && permissions.size()==6,"complete selected steps");
    reset(); failGrant=true;
    result=run(); check(!result.ok && own && browser && !keyboard && rotate,"permission failure stops following writes");
    failGrant=false; reset();
    initial.eligibility=Eligibility::UpdateOnly;
    result=run(); check(!result.ok && writes==0,"already provisioned blocked");
    initial.eligibility=Eligibility::Resume; initial.owner=Owner::Workstation;
    initial.workstation=initial.browserPrint=PackageState::Installed;
    app=browser=own=true;
    result=run(); check(result.ok && verifies==0 && permissions.size()==6 && keyboard && !rotate,"resume skips existing packages and owner");
    reset(); req.options={false,false,false,false,false,true};
    initial.eligibility=Eligibility::Candidate; initial.owner=Owner::None;
    initial.workstation=initial.browserPrint=PackageState::Missing;
    result=run(); check(result.ok && writes==1 && !rotate && !app && !own,"optional rotation-only setup");
    std::cout<<"FleetDeck initial setup tests passed.\n";
}
