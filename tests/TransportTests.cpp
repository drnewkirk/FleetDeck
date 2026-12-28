#include "adb/AdbClient.hpp"
#include <cstdlib>
#include <iostream>
using namespace fleetdeck;
void check(bool pass,const char* msg) {
    if(!pass) {std::cerr<<"FAIL: "<<msg<<'\n';std::exit(1);}
}
ProcessResult ok(std::string s) {return {0,false,std::move(s),{}};}
int main() {
    const std::string fixture="List of devices attached\r\n"
        "USB1 device model:SM_X300 transport_id:1\r\n"
        "USB2 device model:SM_X300 transport_id:2\r\n"
        "192.0.2.2:5555 device transport_id:3\r\n"
        "emulator-5554 device transport_id:4\r\n"
        "UNAUTH unauthorized transport_id:5\r\n";
    auto devices=parseDevices(fixture);
    check(devices.size()==5,"fixture parsed");
    int calls=0;
    resolveUsbTransports(devices,[&](const auto& a) {
        ++calls;
        if(a==std::vector<std::string>{"-s","USB1","get-devpath"})return ok("usb:1-2\r\n");
        if(a==std::vector<std::string>{"-s","USB2","get-devpath"})return ok("unknown\r\n");
        if(a==std::vector<std::string>{"-d","get-serialno"})return ProcessResult{1,false,"error: more than one device",""};
        std::exit(2);
    });
    check(calls==3,"only authorized unknown transports probed");
    check(devices[0].transport=="USB" && devices[1].transport=="ADB","only confirmed USB");
    check(devices[2].transport=="Wireless" && devices[3].transport=="Emulator","not promoted");
    devices=parseDevices(fixture);
    resolveUsbTransports(devices,[](const auto& a){return a[0]=="-d"?ok("USB2\r\n"):ok("unknown");});
    check(devices[0].transport=="ADB" && devices[1].transport=="USB","single USB fallback");
    devices=parseDevices(fixture);
    resolveUsbTransports(devices,[](const auto& a){return a[0]=="-d"?ok("192.0.2.2:5555"):ok("usb:");});
    check(devices[0].transport=="ADB" && devices[1].transport=="ADB" && devices[2].transport=="Wireless","no invalid promotion");
    std::cout<<"Transport tests passed\n";
}
