#pragma once
#include "adb/AdbClient.hpp"
#include <functional>
#include <optional>

namespace fleetdeck {

enum class Owner { Unknown, None, Workstation, Other };
enum class PackageState { Unknown, Missing, Installed };
enum class Eligibility { Review, Candidate, Resume, UpdateOnly, ExitKiosk, Blocked };

struct ProvisionStatus {
    bool complete = false;
    bool pin = false;
    bool emergency = false;
    bool bluetooth = false;
    bool wifiProfile = false;
    bool wifiDeviceMac = false;
    bool kioskActive = false;
    bool kioskEnabled = false;
    bool managedHome = false;
};

struct Inventory {
    std::string endpoint;
    std::string serial;
    std::string model;
    std::string bluetoothMac;
    int sdk = 0;
    Owner owner = Owner::Unknown;
    PackageState workstation = PackageState::Unknown;
    PackageState browserPrint = PackageState::Unknown;
    std::string workstationVersion;
    std::string browserPrintVersion;
    std::optional<int> users, accounts;
    std::optional<bool> keyboard, rotation;
    std::optional<ProvisionStatus> provisioning;
    Eligibility eligibility = Eligibility::Review;
    std::string reason;
    std::vector<std::string> warnings;
};

using ReadCommand = std::function<ProcessResult(const std::vector<std::string>&)>;

Owner parseOwner(const std::string& output);
std::optional<int> parseUserCount(const std::string& output);
std::optional<int> parseAccountCount(const std::string& output);
std::optional<ProvisionStatus> parseProvisionStatus(const std::string& output);
std::string normalizeBluetoothMac(const std::string& output);
const char* ownerLabel(Owner owner);
const char* packageLabel(PackageState state);
const char* eligibilityLabel(Eligibility eligibility);

// All commands passed to reader are fixed read-only shell queries.
Inventory collectInventory(const Device& device, const ReadCommand& reader);
Inventory inspectDevice(const std::string& adb, const Device& device);
}
