#include "adb/Process.hpp"

#include <algorithm>
#include <chrono>
#include <thread>
#include <stdexcept>
#include <vector>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#else
#include <cerrno>
#include <csignal>
#include <cstring>
#include <fcntl.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
extern char** environ;
#endif

namespace fleetdeck {
namespace {
constexpr std::size_t MaxOutput = 1024 * 1024;

void appendOutput(ProcessResult& result, const char* bytes, std::size_t count) {
    if (result.output.size() < MaxOutput) {
        result.output.append(bytes, std::min(count, MaxOutput - result.output.size()));
    }
}

#ifdef _WIN32
std::wstring wide(const std::string& value) {
    if (value.empty()) return {};
    const int length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(),
                                          static_cast<int>(value.size()), nullptr, 0);
    if (length == 0) throw std::runtime_error("Invalid UTF-8 executable or argument");
    std::wstring result(length, L'\0');
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(),
                        static_cast<int>(value.size()), result.data(), length);
    return result;
}

// Windows CRT argument quoting: double backslashes before a quote or closing quote.
std::wstring quote(const std::wstring& argument) {
    std::wstring out = L"\"";
    std::size_t slashes = 0;
    for (wchar_t ch : argument) {
        if (ch == L'\\') { ++slashes; continue; }
        if (ch == L'"') {
            out.append(slashes * 2 + 1, L'\\');
            out += ch;
        } else {
            out.append(slashes, L'\\');
            out += ch;
        }
        slashes = 0;
    }
    out.append(slashes * 2, L'\\');
    out += L'"';
    return out;
}

struct Handle {
    HANDLE value = nullptr;
    ~Handle() { if (value && value != INVALID_HANDLE_VALUE) CloseHandle(value); }
    void close() {
        if (value && value != INVALID_HANDLE_VALUE) CloseHandle(value);
        value = nullptr;
    }
};

#else
struct Fd {
    int value = -1;
    ~Fd() { close(); }
    void close() { if (value >= 0) ::close(value); value = -1; }
};
#endif
}

ProcessResult runProcess(const std::string& executable,
                         const std::vector<std::string>& arguments,
                         std::chrono::milliseconds timeout) {
    ProcessResult result;
    if (executable.empty()) { result.error = "Executable path is empty"; return result; }
    const auto deadline = std::chrono::steady_clock::now() + timeout;

#ifdef _WIN32
    std::wstring command;
    try {
        command = quote(wide(executable));
        for (const auto& arg : arguments) command += L" " + quote(wide(arg));
    } catch (const std::exception& e) {
        result.error = e.what();
        return result;
    }
    SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
    Handle readPipe, writePipe, input;
    if (!CreatePipe(&readPipe.value, &writePipe.value, &sa, 0) ||
        !SetHandleInformation(readPipe.value, HANDLE_FLAG_INHERIT, 0)) {
        result.error = "Could not create process pipes";
        return result;
    }
    input.value = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                              &sa, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (input.value == INVALID_HANDLE_VALUE) {
        result.error = "Could not open NUL";
        return result;
    }

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = input.value;
    si.hStdOutput = writePipe.value;
    si.hStdError = writePipe.value;
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(nullptr, command.data(), nullptr, nullptr, TRUE,
                        CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
        result.error = "Cannot launch executable (Windows error " +
                       std::to_string(GetLastError()) + ")";
        return result;
    }
    Handle process{pi.hProcess}, primaryThread{pi.hThread};
    writePipe.close();
    auto drain = [&]() {
        char buffer[4096];
        DWORD available = 0, count = 0;
        // Bound each drain pass so a noisy child cannot defeat the timeout.
        for (int i = 0; i < 64; ++i) {
            if (!PeekNamedPipe(readPipe.value, nullptr, 0, nullptr, &available, nullptr)
                || available == 0) break;
            if (!ReadFile(readPipe.value, buffer,
                          std::min<DWORD>(available, sizeof(buffer)), &count, nullptr)
                || count == 0) break;
            appendOutput(result, buffer, count);
        }
    };
    for (;;) {
        drain();
        const DWORD status = WaitForSingleObject(process.value, 25);
        if (status == WAIT_OBJECT_0) {
            DWORD code = 0;
            if (GetExitCodeProcess(process.value, &code)) result.exitCode = static_cast<int>(code);
            else result.error = "Could not read process exit code";
            drain();
            break;
        }
        if (status == WAIT_FAILED || std::chrono::steady_clock::now() >= deadline) {
            result.timedOut = status != WAIT_FAILED;
            if (!result.timedOut) result.error = "Process wait failed";
            TerminateProcess(process.value, 1);
            WaitForSingleObject(process.value, 1000);
            drain();
            break;
        }
    }
#else
    int pipes[2];
    if (pipe2(pipes, O_CLOEXEC) != 0) {
        result.error = std::strerror(errno);
        return result;
    }
    Fd readPipe{pipes[0]}, writePipe{pipes[1]};
    Fd input{::open("/dev/null", O_RDONLY | O_CLOEXEC)};
    if (input.value < 0 || fcntl(readPipe.value, F_SETFL, O_NONBLOCK) < 0) {
        result.error = "Could not prepare process pipes";
        return result;
    }
    std::vector<char*> argv;
    argv.push_back(const_cast<char*>(executable.c_str()));
    for (const auto& arg : arguments) argv.push_back(const_cast<char*>(arg.c_str()));
    argv.push_back(nullptr);
    posix_spawn_file_actions_t actions;
    int rc = posix_spawn_file_actions_init(&actions);
    if (rc != 0) { result.error = std::strerror(rc); return result; }
    rc = posix_spawn_file_actions_adddup2(&actions, input.value, STDIN_FILENO);
    if (rc == 0) rc = posix_spawn_file_actions_adddup2(&actions, writePipe.value, STDOUT_FILENO);
    if (rc == 0) rc = posix_spawn_file_actions_adddup2(&actions, writePipe.value, STDERR_FILENO);
    pid_t child = -1;
    if (rc == 0) rc = posix_spawnp(&child, executable.c_str(), &actions, nullptr, argv.data(), environ);
    posix_spawn_file_actions_destroy(&actions);
    if (rc != 0) {
        result.error = "Cannot launch executable: " + std::string(std::strerror(rc));
        return result;
    }
    writePipe.close();

    auto drain = [&]() {
        char buffer[4096];
        for (int i = 0; i < 64; ++i) {
            const ssize_t count = read(readPipe.value, buffer, sizeof(buffer));
            if (count > 0) appendOutput(result, buffer, static_cast<std::size_t>(count));
            else if (count < 0 && errno == EINTR) continue;
            else break;
        }
    };
    int status = 0;
    for (;;) {
        drain();
        const pid_t done = waitpid(child, &status, WNOHANG);
        if (done == child) {
            if (WIFEXITED(status)) result.exitCode = WEXITSTATUS(status);
            else if (WIFSIGNALED(status)) result.exitCode = 128 + WTERMSIG(status);
            drain();
            break;
        }
        if (done < 0 && errno != EINTR) {
            result.error = "waitpid failed: " + std::string(std::strerror(errno));
            break;
        }
        if (std::chrono::steady_clock::now() >= deadline) {
            result.timedOut = true;
            kill(child, SIGKILL);
            while (waitpid(child, &status, 0) < 0 && errno == EINTR) {}
            drain();
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(25));
    }
#endif
    return result;
}
}
