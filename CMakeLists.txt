cmake_minimum_required(VERSION 3.20)
project(FleetDeck VERSION 0.5.0 LANGUAGES CXX)

# Match the statically linked vcpkg CRT on Windows release builds.
if(MSVC AND VCPKG_TARGET_TRIPLET STREQUAL "x64-windows-static")
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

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
    src/provision/ConfigImport.cpp
    src/provision/Batch.cpp
    src/apk/ApkInfo.cpp)
target_include_directories(fleetdeck_core PUBLIC src)
target_link_libraries(fleetdeck_core PUBLIC Threads::Threads nlohmann_json::nlohmann_json)

if(FLEETDECK_BUILD_GUI)
    find_package(imgui CONFIG REQUIRED)
    find_package(glfw3 CONFIG REQUIRED)
    find_package(OpenGL REQUIRED)
    find_package(nfd CONFIG REQUIRED)

    add_executable(FleetDeck src/main.cpp src/ui/DeviceView.cpp
        src/ui/InstallationView.cpp src/ui/FleetView.cpp src/ui/InventoryView.cpp src/ui/SetupView.cpp src/ui/ImportView.cpp src/ui/BatchView.cpp)
    target_link_libraries(FleetDeck PRIVATE fleetdeck_core imgui::imgui glfw OpenGL::GL nfd::nfd)
    install(TARGETS FleetDeck RUNTIME DESTINATION .)
    install(FILES README.md RELEASE-TESTING.md DESTINATION .)
    if(DEFINED VCPKG_INSTALLED_DIR AND DEFINED VCPKG_TARGET_TRIPLET)
        file(GLOB portNotices "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/share/*/copyright")
        foreach(notice IN LISTS portNotices)
            get_filename_component(portDir "${notice}" DIRECTORY)
            get_filename_component(port "${portDir}" NAME)
            install(FILES "${notice}" DESTINATION "licenses/${port}")
        endforeach()
    endif()
endif()

if(BUILD_TESTING)
    add_executable(fleetdeck_transport_tests tests/TransportTests.cpp)
    target_link_libraries(fleetdeck_transport_tests PRIVATE fleetdeck_core)
    add_test(NAME fleetdeck_transport_tests COMMAND fleetdeck_transport_tests)
    add_executable(fleetdeck_tests tests/CoreTests.cpp)
    target_link_libraries(fleetdeck_tests PRIVATE fleetdeck_core)
    add_test(NAME fleetdeck_core_tests COMMAND fleetdeck_tests)
    add_executable(fleetdeck_inventory_tests tests/InventoryTests.cpp)
    target_link_libraries(fleetdeck_inventory_tests PRIVATE fleetdeck_core)
    add_test(NAME fleetdeck_inventory_tests COMMAND fleetdeck_inventory_tests)
    add_executable(fleetdeck_setup_tests tests/SetupTests.cpp)
    target_link_libraries(fleetdeck_setup_tests PRIVATE fleetdeck_core)
    add_test(NAME fleetdeck_setup_tests COMMAND fleetdeck_setup_tests)
    add_executable(fleetdeck_import_tests tests/ImportTests.cpp)
    target_link_libraries(fleetdeck_import_tests PRIVATE fleetdeck_core)
    add_test(NAME fleetdeck_import_tests COMMAND fleetdeck_import_tests)
    add_executable(fleetdeck_batch_tests tests/BatchTests.cpp)
    target_link_libraries(fleetdeck_batch_tests PRIVATE fleetdeck_core)
    add_test(NAME fleetdeck_batch_tests COMMAND fleetdeck_batch_tests)
endif()
