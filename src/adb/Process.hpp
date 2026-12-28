#pragma once

#include <chrono>
#include <string>
#include <vector>

namespace fleetdeck {

struct ProcessResult {
    int exitCode = -1;
    bool timedOut = false;
    std::string output;
    std::string error;

    [[nodiscard]] bool ok() const {
        return exitCode == 0 && !timedOut && error.empty();
    }
};

// Runs an executable directly, without a shell.
ProcessResult runProcess(const std::string& executable,
                         const std::vector<std::string>& arguments,
                         std::chrono::milliseconds timeout = std::chrono::seconds(15));

}
