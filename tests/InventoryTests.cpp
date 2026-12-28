#include "provision/Inventory.hpp"
#include <iostream>
#include <map>
#include <cstdlib>

using namespace fleetdeck;
void check(bool ok,const char* msg) {
    if (!ok) { std::cerr<<"FAIL: "<<msg<<'\n'; std::exit(1); }
}
using Answers=std::map<std::vector<std::string>,ProcessResult>;
ProcessResult answer(std::string out) { return {0,false,std::move(out),{}}; }

int main() {
    const std::string ours="User 0: admin=com.example.workstation/.WorkstationDeviceAdmin,DeviceOwner";
    const std::string other="User 0: admin=other.app/.Receiver,DeviceOwner";
    const std::string incomplete="Result: Bundle[{status=OK, complete=false, pin_configured=false, "
        "emergency_configured=false, bluetooth_configured=false, wifi_profile=false, "
        "wifi_device_mac_verified=false, kiosk_active=false, kiosk_enabled=false, managed_home=false}]";
    const std::string complete="Result: Bundle[{kiosk_active=false, status=OK, bluetooth_configured=true, "
        "complete=true, wifi_device_mac_verified=true, emergency_configured=true, managed_home=false, "
        "wifi_profile=true, kiosk_enabled=false, pin_configured=true}]";
    check(parseOwner("")==Owner::None,"empty successful owner list");
    check(parseOwner("0 owners:")==Owner::None,"explicit zero owners");
    check(parseOwner("1 owner:\r\n "+ours+"\r\n")==Owner::Workstation,"header and CRLF");
    check(parseOwner(other)==Owner::Other,"other owner");
    check(parseOwner(ours+"\nUser 10: admin=other.app/.Receiver,ProfileOwner")==Owner::Other,"additional profile owner");
    check(parseOwner("Unknown command")==Owner::Unknown,"unrecognized owner output");
    check(parseUserCount("Users:\n  UserInfo{0:null:4c13} running\n")==1,"single Android user");
    check(parseUserCount("Users:\n UserInfo{0:Owner:4c13} running\n UserInfo{10:Work:30}")==2,"multiple users");
    check(!parseUserCount("Users: unexpected"),"invalid user list");
    check(parseAccountCount("User UserInfo{0:Owner:4c13}:\n  Accounts: 0\n history")==0,"no accounts");
    check(parseAccountCount("Accounts: 1\nAccount {name=fixture-private,type=com.google}")==1,"account count only");
    check(!parseAccountCount("Accounts: 0\nAccounts: 0"),"ambiguous counts");
    check(!parseAccountCount("Permission denial"),"no count");
    check(parseProvisionStatus(complete) && parseProvisionStatus(complete)->complete,"complete Bundle");
    check(parseProvisionStatus(incomplete) && !parseProvisionStatus(incomplete)->complete,"incomplete Bundle");
    check(!parseProvisionStatus("Result: Bundle[{status=OK, complete=true}]"),"missing flags rejected");
    check(!parseProvisionStatus("Result: Bundle[{status=DEVICE_OWNER_REQUIRED}]"),"provider failure");
    check(normalizeBluetoothMac("ac:12:34:56:78:90\r\n")=="AC:12:34:56:78:90","MAC normalized");
    check(normalizeBluetoothMac("02:00:00:00:00:00").empty(),"placeholder MAC rejected");

    Device d{"TEST001","device","SM_X308U","test","USB"};
    Answers a{
        {{"getprop","ro.build.version.sdk"},answer("37")},
        {{"getprop","ro.serialno"},answer("TEST001")},
        {{"dpm","list-owners"},answer("")},
        {{"pm","list","packages","--user","0","com.example.workstation"},answer("")},
        {{"pm","list","packages","--user","0","com.zebra.browserprint"},answer("")},
        {{"settings","get","secure","bluetooth_address"},answer("AC:12:34:56:78:90")},
        {{"settings","get","secure","show_ime_with_hard_keyboard"},answer("1")},
        {{"settings","get","system","accelerometer_rotation"},answer("0")},
        {{"pm","list","users"},answer("Users:\n UserInfo{0:null:4c13} running")},
        {{"dumpsys","account"},answer("Accounts: 0")}
    };
    auto run=[&] {
        return collectInventory(d,[&](const auto& args) {
            check(a.contains(args),"only expected read-only commands used");
            return a.at(args);
        });
    };
    check(run().eligibility==Eligibility::Candidate,"fresh tablet candidate");
    a[{"dumpsys","account"}]=answer("Accounts: 1\nAccount {name=private-fixture,type=com.google}");
    check(run().eligibility==Eligibility::Blocked,"existing account blocks candidate");
    a[{"dumpsys","account"}]=answer("Unknown command");
    check(run().eligibility==Eligibility::Review,"uncertain count fails closed");
    a[{"dpm","list-owners"}]=answer(other);
    check(run().eligibility==Eligibility::Blocked,"third-party owner blocked");
    a[{"dpm","list-owners"}]=answer("Error: unknown command");
    check(run().owner==Owner::Unknown,"shell error with successful exit is not no owner");
    a[{"dpm","list-owners"}]=answer(ours);
    a[{"pm","list","packages","--user","0","com.example.workstation"}]=answer("package:com.example.workstation");
    a[{"dumpsys","package","com.example.workstation"}]=answer("  versionName=1.0.0-rc1\n");
    const std::vector<std::string> status{"content","call","--uri","content://com.example.workstation.provisioning","--method","provisioning_status"};
    a[status]=answer(incomplete);
    check(run().eligibility==Eligibility::Resume,"incomplete setup");
    a[status]=answer(complete);
    const auto existing=run();
    check(existing.eligibility==Eligibility::UpdateOnly && existing.workstationVersion=="1.0.0-rc1","already provisioned with version");
    auto locked=complete; auto pos=locked.find("kiosk_active=false"); locked.replace(pos,18,"kiosk_active=true");
    a[status]=answer(locked);
    check(run().eligibility==Eligibility::ExitKiosk,"active kiosk requires maintenance");
    a[status]=answer("Result: Bundle[{status=OK}]");
    check(run().eligibility==Eligibility::Review,"old provider or incomplete result");
    d.state="unauthorized";
    check(collectInventory(d,[](const auto&){check(false,"unauthorized device must not be queried");return ProcessResult{};}).eligibility==Eligibility::Blocked,"unauthorized skipped");
    std::cout<<"FleetDeck inventory tests passed.\n";
}
