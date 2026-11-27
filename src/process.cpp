#include "uefiseven_iso/process.hpp"
#include "uefiseven_iso/bytes.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdlib>
#include <format>
#include <fstream>
#include <random>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/utsname.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace uefiseven_iso {
namespace {

#ifdef _WIN32
std::wstring utf8_to_wide(std::string_view s) {
    if (s.empty()) {
        return {};
    }
    const int needed = MultiByteToWideChar(
        CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (needed <= 0) {
        return std::wstring(s.begin(), s.end());
    }
    std::wstring out(static_cast<std::size_t>(needed), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), needed);
    return out;
}

std::string wide_to_utf8(std::wstring_view ws) {
    if (ws.empty()) {
        return {};
    }
    const int needed = WideCharToMultiByte(
        CP_UTF8, 0, ws.data(), static_cast<int>(ws.size()), nullptr, 0, nullptr, nullptr);
    if (needed <= 0) {
        return {};
    }
    std::string out(static_cast<std::size_t>(needed), '\0');
    WideCharToMultiByte(
        CP_UTF8, 0, ws.data(), static_cast<int>(ws.size()), out.data(), needed, nullptr, nullptr);
    return out;
}

/// Quote a single argument following Microsoft's CommandLineToArgvW rules.
std::wstring quote_win_arg(std::wstring_view arg) {
    if (!arg.empty() && arg.find_first_of(L" \t\n\v\"") == std::wstring_view::npos) {
        return std::wstring(arg);
    }
    std::wstring out;
    out.push_back(L'"');
    for (std::size_t i = 0; i < arg.size(); ++i) {
        std::size_t num_bs = 0;
        while (i < arg.size() && arg[i] == L'\\') {
            ++num_bs;
            ++i;
        }
        if (i == arg.size()) {
            out.append(num_bs * 2, L'\\');
            break;
        } else if (arg[i] == L'"') {
            out.append(num_bs * 2 + 1, L'\\');
            out.push_back(L'"');
        } else {
            out.append(num_bs, L'\\');
            out.push_back(arg[i]);
        }
    }
    out.push_back(L'"');
    return out;
}
#endif

#ifdef _WIN32
bool is_existing_file_win32(const std::filesystem::path& p) noexcept {
    const DWORD attrs = GetFileAttributesW(p.c_str());
    return attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

std::filesystem::path resolve_exe_path_win32(const std::filesystem::path& p) {
    std::error_code ec;
    auto abs_p = std::filesystem::absolute(p, ec);
    return ec ? p : abs_p;
}
#endif

std::string join_cmd(const std::vector<std::string>& cmd) {
    std::string out;
    for (std::size_t i = 0; i < cmd.size(); ++i) {
        if (i > 0) {
            out.push_back(' ');
        }
        out += cmd[i];
    }
    return out;
}

} // namespace

bool is_wsl() {
#ifdef _WIN32
    return false;
#else
    std::error_code ec;
    if (std::filesystem::exists("/proc/sys/fs/binfmt_misc/WSLInterop", ec)) {
        return true;
    }
    struct utsname uts{};
    if (uname(&uts) == 0) {
        return ascii_lower(uts.release).contains("microsoft");
    }
    return false;
#endif
}

std::string to_win_path(const std::filesystem::path& path) {
    std::error_code ec;
    const auto resolved = std::filesystem::weakly_canonical(path, ec);
    const auto& effective = ec ? path : resolved;
#ifdef _WIN32
    return wide_to_utf8(effective.wstring());
#else
    const std::string s = effective.generic_string();
    if (s.size() >= 6 && s.starts_with("/mnt/") &&
        ((s[5] >= 'a' && s[5] <= 'z') || (s[5] >= 'A' && s[5] <= 'Z')) &&
        (s.size() == 6 || s[6] == '/')) {
        const char drive = ascii_toupper_char(s[5]);
        std::string rest = (s.size() > 7) ? s.substr(7) : std::string{};
        for (char& c : rest) {
            if (c == '/') {
                c = '\\';
            }
        }
        return std::format("{}:\\{}", drive, rest);
    }
    return s;
#endif
}

bool tool_is_windows_exe(const std::filesystem::path& tool) {
#ifdef _WIN32
    (void)tool;
    return true;
#else
    return iequals_ascii(tool.extension().string(), ".exe");
#endif
}

std::string format_path_for(
    const std::filesystem::path& tool, const std::filesystem::path& path) {
    if (tool_is_windows_exe(tool)) {
        return to_win_path(path);
    }
    std::error_code ec;
    const auto resolved = std::filesystem::weakly_canonical(path, ec);
    return (ec ? path : resolved).string();
}

std::optional<std::filesystem::path> find_executable(std::string_view name) {
#ifdef _WIN32
    const std::wstring wname = utf8_to_wide(name);
    if (wname.find_first_of(L"\\/") != std::wstring::npos) {
        const std::filesystem::path p(wname);
        if (is_existing_file_win32(p)) {
            return resolve_exe_path_win32(p);
        }
        return std::nullopt;
    }

    const DWORD len = GetEnvironmentVariableW(L"PATH", nullptr, 0);
    std::wstring path_env;
    if (len > 0) {
        path_env.resize(len);
        const DWORD got = GetEnvironmentVariableW(L"PATH", path_env.data(), len);
        path_env.resize(got);
    }

    std::vector<std::wstring> suffixes{L""};
    const bool has_ext = std::filesystem::path(wname).has_extension();
    if (!has_ext) {
        suffixes.push_back(L".exe");
        suffixes.push_back(L".cmd");
        suffixes.push_back(L".bat");
    }

    std::size_t start = 0;
    while (start <= path_env.size()) {
        const auto sep = path_env.find(L';', start);
        const auto dir_view = (sep == std::wstring::npos)
                                  ? std::wstring_view(path_env).substr(start)
                                  : std::wstring_view(path_env).substr(start, sep - start);
        if (!dir_view.empty()) {
            std::filesystem::path dir(dir_view);
            for (const auto& suf : suffixes) {
                const auto cand = dir / (wname + suf);
                if (is_existing_file_win32(cand)) {
                    return resolve_exe_path_win32(cand);
                }
            }
        }
        if (sep == std::wstring::npos) {
            break;
        }
        start = sep + 1;
    }
    return std::nullopt;
#else
    std::error_code ec;
    if (name.contains('/')) {
        const std::filesystem::path p(name);
        if (std::filesystem::is_regular_file(p, ec) && ::access(p.c_str(), X_OK) == 0) {
            return std::filesystem::weakly_canonical(p, ec);
        }
        return std::nullopt;
    }
    const char* env_path = std::getenv("PATH");
    if (!env_path) {
        return std::nullopt;
    }
    const std::string_view pv(env_path);
    std::size_t start = 0;
    while (start <= pv.size()) {
        const auto sep = pv.find(':', start);
        const auto dir = (sep == std::string_view::npos) ? pv.substr(start)
                                                         : pv.substr(start, sep - start);
        if (!dir.empty()) {
            const auto cand = std::filesystem::path(dir) / name;
            if (std::filesystem::is_regular_file(cand, ec) && ::access(cand.c_str(), X_OK) == 0) {
                return std::filesystem::weakly_canonical(cand, ec);
            }
        }
        if (sep == std::string_view::npos) {
            break;
        }
        start = sep + 1;
    }
    return std::nullopt;
#endif
}

std::vector<std::filesystem::path> default_adk_oscdimg_paths() {
#ifdef _WIN32
    const std::array<std::filesystem::path, 2> roots = {
        std::filesystem::path("C:/Program Files (x86)"),
        std::filesystem::path("C:/Program Files"),
    };
#else
    const std::array<std::filesystem::path, 2> roots = {
        std::filesystem::path("/mnt/c/Program Files (x86)"),
        std::filesystem::path("/mnt/c/Program Files"),
    };
#endif
    std::vector<std::filesystem::path> out;
    for (const auto& root : roots) {
        out.push_back(root / "Windows Kits/10/Assessment and Deployment Kit/Deployment Tools/amd64/Oscdimg/oscdimg.exe");
        out.push_back(root / "Windows Kits/10/Assessment and Deployment Kit/Deployment Tools/x86/Oscdimg/oscdimg.exe");
    }
    return out;
}

std::expected<std::filesystem::path, std::string> find_tool(
    const std::optional<std::string>& explicit_path,
    std::span<const std::string_view> candidates,
    std::span<const std::filesystem::path> extra_paths) {
#ifndef _WIN32
    std::error_code ec;
#endif
    if (explicit_path.has_value()) {
#ifdef _WIN32
        const std::filesystem::path p(utf8_to_wide(*explicit_path));
        if (is_existing_file_win32(p)) {
            return resolve_exe_path_win32(p);
        }
#else
        const std::filesystem::path p(*explicit_path);
        if (std::filesystem::is_regular_file(p, ec)) {
            return std::filesystem::weakly_canonical(p, ec);
        }
#endif
        if (auto found = find_executable(*explicit_path); found.has_value()) {
            return *found;
        }
        return std::unexpected("Specified tool not found: " + *explicit_path);
    }

    for (std::string_view name : candidates) {
        if (auto found = find_executable(name); found.has_value()) {
            return *found;
        }
    }

    for (const auto& p : extra_paths) {
#ifdef _WIN32
        if (is_existing_file_win32(p)) {
            return resolve_exe_path_win32(p);
        }
#else
        if (std::filesystem::is_regular_file(p, ec)) {
            return std::filesystem::weakly_canonical(p, ec);
        }
#endif
    }

    std::string tried;
    for (std::size_t i = 0; i < candidates.size(); ++i) {
        if (i > 0) {
            tried += ", ";
        }
        tried += candidates[i];
    }
    return std::unexpected("Required tool not found. Tried: [" + tried + "]");
}

std::expected<ProcessResult, std::string> run_tool(
    const std::vector<std::string>& cmd,
    const std::optional<std::filesystem::path>& cwd,
    const std::optional<std::string>& stdin_text,
    bool check) {
    if (cmd.empty()) {
        return std::unexpected("Empty command vector");
    }

#ifdef _WIN32
    SECURITY_ATTRIBUTES sa{};
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = TRUE;

    HANDLE out_rd = nullptr;
    HANDLE out_wr = nullptr;
    if (!CreatePipe(&out_rd, &out_wr, &sa, 0)) {
        return std::unexpected("CreatePipe(stdout) failed");
    }
    SetHandleInformation(out_rd, HANDLE_FLAG_INHERIT, 0);

    HANDLE in_rd = nullptr;
    HANDLE in_wr = nullptr;
    if (!CreatePipe(&in_rd, &in_wr, &sa, 0)) {
        CloseHandle(out_rd);
        CloseHandle(out_wr);
        return std::unexpected("CreatePipe(stdin) failed");
    }
    SetHandleInformation(in_wr, HANDLE_FLAG_INHERIT, 0);

    std::wstring cmdline;
    for (std::size_t i = 0; i < cmd.size(); ++i) {
        if (i > 0) {
            cmdline.push_back(L' ');
        }
        cmdline += quote_win_arg(utf8_to_wide(cmd[i]));
    }

    std::wstring wcwd;
    const wchar_t* cwd_ptr = nullptr;
    if (cwd.has_value()) {
        wcwd = cwd->wstring();
        cwd_ptr = wcwd.c_str();
    }

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = in_rd;
    si.hStdOutput = out_wr;
    si.hStdError = out_wr;

    PROCESS_INFORMATION pi{};
    const BOOL ok = CreateProcessW(
        nullptr,
        cmdline.data(),
        nullptr,
        nullptr,
        TRUE,
        CREATE_NO_WINDOW,
        nullptr,
        cwd_ptr,
        &si,
        &pi);

    CloseHandle(out_wr);
    CloseHandle(in_rd);

    if (!ok) {
        const DWORD err = GetLastError();
        CloseHandle(out_rd);
        CloseHandle(in_wr);
        return std::unexpected(std::format(
            "CreateProcessW failed (err={}) for: {}", err, join_cmd(cmd)));
    }

    if (stdin_text.has_value() && !stdin_text->empty()) {
        const char* p = stdin_text->data();
        std::size_t remaining = stdin_text->size();
        while (remaining > 0) {
            DWORD written = 0;
            const auto to_write = static_cast<DWORD>(std::min(remaining, std::size_t{4096}));
            if (!WriteFile(in_wr, p, to_write, &written, nullptr) || written == 0) {
                break;
            }
            p += written;
            remaining -= written;
        }
    }
    CloseHandle(in_wr);

    std::string output;
    std::array<char, 4096> buf{};
    DWORD read_bytes = 0;
    while (ReadFile(out_rd, buf.data(), static_cast<DWORD>(buf.size()), &read_bytes, nullptr) &&
           read_bytes > 0) {
        output.append(buf.data(), read_bytes);
    }
    CloseHandle(out_rd);

    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD exit_code = 1;
    GetExitCodeProcess(pi.hProcess, &exit_code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);

    ProcessResult res{static_cast<int>(exit_code), std::move(output)};
    if (check && res.exit_code != 0) {
        return std::unexpected(std::format(
            "Command failed (rc={}): {}\n{}", res.exit_code, join_cmd(cmd), res.output));
    }
    return res;
#else
    int in_pipe[2]{-1, -1};
    int out_pipe[2]{-1, -1};
    if (::pipe(in_pipe) != 0 || ::pipe(out_pipe) != 0) {
        if (in_pipe[0] >= 0) ::close(in_pipe[0]);
        if (in_pipe[1] >= 0) ::close(in_pipe[1]);
        return std::unexpected("pipe() failed");
    }

    const pid_t pid = ::fork();
    if (pid < 0) {
        ::close(in_pipe[0]);
        ::close(in_pipe[1]);
        ::close(out_pipe[0]);
        ::close(out_pipe[1]);
        return std::unexpected("fork() failed");
    }

    if (pid == 0) {
        ::dup2(in_pipe[0], STDIN_FILENO);
        ::dup2(out_pipe[1], STDOUT_FILENO);
        ::dup2(out_pipe[1], STDERR_FILENO);
        ::close(in_pipe[0]);
        ::close(in_pipe[1]);
        ::close(out_pipe[0]);
        ::close(out_pipe[1]);

        if (cwd.has_value()) {
            if (::chdir(cwd->c_str()) != 0) {
                ::_exit(127);
            }
        }
        std::vector<char*> argv;
        argv.reserve(cmd.size() + 1);
        for (const std::string& arg : cmd) {
            argv.push_back(const_cast<char*>(arg.c_str()));
        }
        argv.push_back(nullptr);
        ::execvp(argv[0], argv.data());
        ::_exit(127);
    }

    ::close(in_pipe[0]);
    ::close(out_pipe[1]);

    if (stdin_text.has_value() && !stdin_text->empty()) {
        const char* p = stdin_text->data();
        std::size_t remaining = stdin_text->size();
        while (remaining > 0) {
            const ssize_t n = ::write(in_pipe[1], p, remaining);
            if (n <= 0) {
                break;
            }
            p += n;
            remaining -= static_cast<std::size_t>(n);
        }
    }
    ::close(in_pipe[1]);

    std::string output;
    std::array<char, 4096> buf{};
    for (;;) {
        const ssize_t n = ::read(out_pipe[0], buf.data(), buf.size());
        if (n <= 0) {
            break;
        }
        output.append(buf.data(), static_cast<std::size_t>(n));
    }
    ::close(out_pipe[0]);

    int status = 0;
    ::waitpid(pid, &status, 0);
    const int exit_code = WIFEXITED(status) ? WEXITSTATUS(status) : 1;

    ProcessResult res{exit_code, std::move(output)};
    if (check && res.exit_code != 0) {
        return std::unexpected(std::format(
            "Command failed (rc={}): {}\n{}", res.exit_code, join_cmd(cmd), res.output));
    }
    return res;
#endif
}

std::expected<std::filesystem::path, std::string> create_temp_dir(
    std::string_view prefix, const std::optional<std::filesystem::path>& base_dir) {
    std::error_code ec;
    const std::filesystem::path parent =
        base_dir.has_value() ? *base_dir : std::filesystem::temp_directory_path(ec);
    if (ec) {
        return std::unexpected("Unable to locate temporary directory: " + ec.message());
    }
    std::filesystem::create_directories(parent, ec);
    if (ec) {
        return std::unexpected("Unable to create parent temp dir: " + parent.string());
    }

    std::random_device rd;
    std::mt19937_64 rng(
        rd() ^ static_cast<std::uint64_t>(
                   std::chrono::high_resolution_clock::now().time_since_epoch().count()));
    std::uniform_int_distribution<std::uint32_t> dist;

    for (int attempt = 0; attempt < 128; ++attempt) {
        const auto candidate = parent / std::format("{}{:08x}", prefix, dist(rng));
        if (std::filesystem::create_directory(candidate, ec) && !ec) {
            return candidate;
        }
    }
    return std::unexpected("Unable to allocate unique temporary directory under: " + parent.string());
}

std::expected<void, std::string> set_path_timestamps_utc(
    const std::filesystem::path& path, std::uint64_t windows_filetime_utc) {
#ifdef _WIN32
    HANDLE h = CreateFileW(
        path.c_str(),
        FILE_WRITE_ATTRIBUTES,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr,
        OPEN_EXISTING,
        FILE_FLAG_BACKUP_SEMANTICS,
        nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        return std::unexpected(std::format(
            "CreateFileW failed setting timestamps on {} (err={})",
            path.string(), GetLastError()));
    }
    FILETIME ft{};
    ft.dwLowDateTime = static_cast<DWORD>(windows_filetime_utc & 0xFFFFFFFFULL);
    ft.dwHighDateTime = static_cast<DWORD>((windows_filetime_utc >> 32U) & 0xFFFFFFFFULL);
    const BOOL ok = SetFileTime(h, &ft, &ft, &ft);
    const DWORD err = ok ? 0 : GetLastError();
    CloseHandle(h);
    if (!ok) {
        return std::unexpected(std::format(
            "SetFileTime failed on {} (err={})", path.string(), err));
    }
    return {};
#else
    constexpr std::uint64_t kEpochDiff100ns = 11644473600ULL * 10000000ULL;
    const std::uint64_t unix_100ns =
        (windows_filetime_utc >= kEpochDiff100ns) ? (windows_filetime_utc - kEpochDiff100ns) : 0ULL;
    struct timespec ts[2]{};
    ts[0].tv_sec = static_cast<time_t>(unix_100ns / 10000000ULL);
    ts[0].tv_nsec = static_cast<long>((unix_100ns % 10000000ULL) * 100ULL);
    ts[1] = ts[0];
    if (::utimensat(AT_FDCWD, path.c_str(), ts, 0) != 0) {
        return std::unexpected("utimensat failed on: " + path.string());
    }
    return {};
#endif
}

} // namespace uefiseven_iso
