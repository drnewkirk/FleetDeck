cmake_minimum_required(VERSION 3.20)
project(FleetDeck VERSION 0.4.1 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(FLEETDECK_BUILD_GUI "Build the desktop application" ON)
include(CTest)
find_package(Threads REQUIRED)
find_package(nlohmann_json CONFIG REQUIRED)

add_library(fleetdeck_core
    src/adb/Process.cpp
    src/adb/AdbClient.cpp
    src/config/Paths.cpp
    src/config/FleetConfig.cpp
    src/provision/Inventory.cpp
    src/provision/InitialSetup.cpp
    src/apk/ApkInfo.cpp)
target_include_directories(fleetdeck_core PUBLIC src)
target_link_libraries(fleetdeck_core PUBLIC Threads::Threads nlohmann_json::nlohmann_json)

if(FLEETDECK_BUILD_GUI)
    find_package(imgui CONFIG REQUIRED)
    find_package(glfw3 CONFIG REQUIRED)
    find_package(OpenGL REQUIRED)
    find_package(nfd CONFIG REQUIRED)

    add_executable(FleetDeck src/main.cpp src/ui/DeviceView.cpp
        src/ui/InstallationView.cpp src/ui/FleetView.cpp src/ui/InventoryView.cpp src/ui/SetupView.cpp)
    target_link_libraries(FleetDeck PRIVATE fleetdeck_core imgui::imgui glfw OpenGL::GL nfd::nfd)
endif()

if(BUILD_TESTING)
    add_executable(fleetdeck_tests tests/CoreTests.cpp)
    target_link_libraries(fleetdeck_tests PRIVATE fleetdeck_core)
    add_test(NAME fleetdeck_core_tests COMMAND fleetdeck_tests)
    add_executable(fleetdeck_inventory_tests tests/InventoryTests.cpp)
    target_link_libraries(fleetdeck_inventory_tests PRIVATE fleetdeck_core)
    add_test(NAME fleetdeck_inventory_tests COMMAND fleetdeck_inventory_tests)
    add_executable(fleetdeck_setup_tests tests/SetupTests.cpp)
    target_link_libraries(fleetdeck_setup_tests PRIVATE fleetdeck_core)
    add_test(NAME fleetdeck_setup_tests COMMAND fleetdeck_setup_tests)
endif()
