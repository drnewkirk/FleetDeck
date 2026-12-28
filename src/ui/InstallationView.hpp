#pragma once
#include "config/Paths.hpp"
#include "apk/ApkInfo.hpp"
#include <array>
#include <future>

namespace fleetdeck {
class InstallationView {
public:
    explicit InstallationView(Paths& paths);
    void draw();
private:
    struct Results { ApkInfo workstation; ApkInfo browserPrint; };
    void validate();
    void collect();
    void save();
    Paths& paths_;
    std::array<char, 4096> aapt_{}, workstation_{}, browserPrint_{};
    std::future<Results> inspection_;
    Results results_;
    bool inspected_ = false;
    std::string status_;
};

// Opens a blocking native dialog on the GUI thread. Returns true only for a
// selected path. Cancel does not change the input.
bool browseFile(std::string& path, const char* label, const char* extensions,
                std::string& error);
void setInput(char* target, std::size_t size, const std::string& path);
void configureFont();
}
