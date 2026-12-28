#pragma once
#include "config/Paths.hpp"
#include <nlohmann/json.hpp>
#include <vector>

namespace fleetdeck {
using Json = nlohmann::json;
Json newFleet();
// Builds the exact Android provider schema; FleetDeck-only fields never leave the PC.
Json providerPayload(const Json& effective, const std::string& bluetoothMac);
Json effectiveConfig(const Json& fleet, const std::string& serial);
std::vector<std::string> validateFleet(const Json& fleet);
bool loadFleet(const fs::path& path, Json& fleet, bool& legacy, std::string& error);
bool saveFleet(const fs::path& path, const Json& fleet, std::string& error);
bool validSerial(const std::string& serial);
}
