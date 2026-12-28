#pragma once

#include <chrono>
#include <string>
#include <string_view>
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


// Sends a bounded private payload through stdin, never argv or a disk file.
// Child output is discarded, including any unexpected echo of the payload.
ProcessResult runPrivateProcess(const std::string& executable,
                                const std::vector<std::string>& arguments,
                                std::string_view input,
                                std::chrono::milliseconds timeout);
}
