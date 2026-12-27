// Child commands are argument vectors. Generated data is never shell input.
#include "value.hpp"
#include <chrono>
#include <csignal>
#include <cstdio>
#include <random>
#include <thread>
#ifdef _WIN32
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif
#endif

namespace bindgen {
static volatile std::sig_atomic_t cancelled;
static bool failed;
static int temporary_count, child_count;
void checkpoint() {
    if (cancelled)
        fail("interrupted");
}
bool cleanup_failed() { return failed || temporary_count || child_count; }
void watch_signals() {
    std::signal(SIGINT, [](int) { cancelled = 1; });
    std::signal(SIGTERM, [](int) { cancelled = 1; });
}
Temporary::Temporary(fs::path parent) {
    std::random_device entropy;
    for (int i = 0; i < 16; ++i) {
        path = parent / (".stage-" + std::to_string(entropy()) + "-" + std::to_string(entropy()));
        if (fs::create_directory(path)) {
            ++temporary_count;
            return;
        }
    }
    fail("cannot create private author directory");
}
Temporary::~Temporary() {
    std::error_code error;
    fs::remove_all(path, error);
    --temporary_count;
    if (error) {
        failed = true;
        std::fputs("meo-bind: could not remove temporary directory\n", stderr);
    }
}
void replace_file(const fs::path &from, const fs::path &to) {
    checkpoint();
#ifdef _WIN32
    check(MoveFileExW(from.c_str(), to.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH),
          "could not replace " + to.u8string());
#else
    fs::rename(from, to);
#endif
}
fs::path executable(const fs::path &arg) {
#ifdef _WIN32
    wchar_t path[32768];
    DWORD length = GetModuleFileNameW(nullptr, path, 32768);
    check(length && length < 32768, "could not locate meo-bind");
    return fs::canonical(path);
#elif defined(__APPLE__)
    char path[4096];
    uint32_t size = sizeof path;
    return fs::canonical(_NSGetExecutablePath(path, &size) == 0 ? fs::path(path) : arg);
#else
    return fs::canonical("/proc/self/exe");
#endif
}
static constexpr size_t maximum = 96 * 1024 * 1024;
#ifdef _WIN32
struct Handle {
    HANDLE fd;
    ~Handle() {
        if (fd && fd != INVALID_HANDLE_VALUE && !CloseHandle(fd))
            failed = true;
    }
};
static std::wstring quoted(std::wstring arg) {
    std::wstring result = L"\"";
    size_t slashes = 0;
    for (wchar_t c : arg) {
        if (c == '\\') {
            ++slashes;
            continue;
        }
        result.append(c == '"' ? slashes * 2 + 1 : slashes, L'\\');
        result += c;
        slashes = 0;
    }
    return result + std::wstring(slashes * 2, L'\\') + L'"';
}
#endif

V run(const V &cwd, const V &args, const V &input, bool capture) {
    checkpoint();
    Temporary work;
    auto in = work.path / "in", out = work.path / "out", err = work.path / "err";
    write(in, input.text);
    auto folder = fs::u8path(cwd.text);
    int status = -1;
#ifdef _WIN32
    {
        SECURITY_ATTRIBUTES secure{sizeof(secure), nullptr, TRUE};
        auto file = [&](const fs::path &p, bool read) {
            HANDLE h =
                CreateFileW(p.c_str(), read ? GENERIC_READ : GENERIC_WRITE, FILE_SHARE_READ, &secure,
                            read ? OPEN_EXISTING : CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (h == INVALID_HANDLE_VALUE)
                fail("cannot redirect child I/O");
            return h;
        };
        Handle a{file(in, true)}, b{file(out, false)}, c{file(err, false)};
        STARTUPINFOW info{};
        info.cb = sizeof(info);
        info.dwFlags = STARTF_USESTDHANDLES;
        info.hStdInput = a.fd;
        info.hStdOutput = b.fd;
        info.hStdError = c.fd;
        PROCESS_INFORMATION process{};
        std::wstring command;
        for (auto &arg : args.items()) {
            if (!command.empty())
                command += L' ';
            command += quoted(fs::u8path(arg.str()).wstring());
        }
        // Establish ownership before letting the tool start its own children.
        // A failed spawn or cancellation also retires any linker or helper.
        Handle group{CreateJobObjectW(nullptr, nullptr)};
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
        limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        if (!group.fd ||
            !SetInformationJobObject(group.fd, JobObjectExtendedLimitInformation, &limits, sizeof limits))
            fail("cannot own author child processes");
        if (!CreateProcessW(nullptr, command.data(), nullptr, nullptr, TRUE,
                            CREATE_NO_WINDOW | CREATE_SUSPENDED, nullptr, folder.c_str(), &info,
                            &process))
            fail("cannot start " + args.at(0).str());
        Handle child{process.hProcess}, thread{process.hThread};
        if (!AssignProcessToJobObject(group.fd, child.fd) || ResumeThread(thread.fd) == DWORD(-1)) {
            TerminateProcess(child.fd, 1);
            WaitForSingleObject(child.fd, INFINITE);
            fail("cannot start supervised author child");
        }
        ++child_count;
        DWORD code;
        for (;;) {
            auto waited = WaitForSingleObject(child.fd, 50);
            if (waited == WAIT_OBJECT_0)
                break;
            LARGE_INTEGER size;
            if (cancelled || waited != WAIT_TIMEOUT || !GetFileSizeEx(b.fd, &size) ||
                size.QuadPart > maximum || !GetFileSizeEx(c.fd, &size) || size.QuadPart > maximum) {
                TerminateJobObject(group.fd, 1);
                WaitForSingleObject(child.fd, INFINITE);
                --child_count;
                fail("child interrupted or output limit exceeded");
            }
        }
        --child_count;
        check(GetExitCodeProcess(child.fd, &code), "cannot read child exit status");
        status = int(code);
    }
#else
    List argv = args.items();
    vector<char *> pointers;
    for (auto &arg : argv)
        pointers.push_back(arg.text.data());
    pointers.push_back(nullptr);
    pid_t pid = fork();
    if (pid < 0)
        fail("cannot start native tool");
    if (!pid) {
        setpgid(0, 0);
        // GNU tar starts gzip itself. Keep this lookup out of the author's PATH.
        if (argv.front().text == "/usr/bin/tar")
            setenv("PATH", "/usr/bin:/bin", 1);
        if (chdir(folder.c_str()) || !freopen(in.c_str(), "rb", stdin) ||
            !freopen(out.c_str(), "wb", stdout) || !freopen(err.c_str(), "wb", stderr))
            _exit(126);
        execv(pointers[0], pointers.data());
        _exit(127);
    }
    ++child_count;
    bool aborted = false;
    while (true) {
        int code = 0;
        auto got = waitpid(pid, &code, WNOHANG);
        if (got == pid) {
            if (WIFEXITED(code))
                status = WEXITSTATUS(code);
            break;
        }
        if (got < 0 && errno != EINTR) {
            failed = true;
            break;
        }
        std::error_code ec;
        if (cancelled || (fs::file_size(out, ec) > maximum && !ec) ||
            (fs::file_size(err, ec) > maximum && !ec)) {
            kill(-pid, SIGKILL);
            kill(pid, SIGKILL);
            aborted = true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(8));
    }
    --child_count;
    check(!aborted, "child interrupted or output limit exceeded");
#endif
    auto result = read(out, maximum), diagnostics = read(err, maximum);
    if (status)
        fail(diagnostics.empty() ? args.at(0).str() + " failed: " + result : diagnostics);
    return capture ? V(result).method("replace", {"\r\n", "\n"}) : V();
}
V clang(const V &tool, const V &args, const V &input) {
    return run(tool.at("root"), tool.at("cc") + args, input);
}
} // namespace bindgen
