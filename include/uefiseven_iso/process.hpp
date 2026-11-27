#pragma once

#include <expected>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace uefiseven_iso {

struct ProcessResult {
    int exit_code{0};
    std::string output;
};

[[nodiscard]] bool is_wsl();
[[nodiscard]] std::string to_win_path(const std::filesystem::path& path);
[[nodiscard]] bool tool_is_windows_exe(const std::filesystem::path& tool);
[[nodiscard]] std::string format_path_for(
    const std::filesystem::path& tool, const std::filesystem::path& path);

[[nodiscard]] std::optional<std::filesystem::path> find_executable(std::string_view name);
[[nodiscard]] std::vector<std::filesystem::path> default_adk_oscdimg_paths();

[[nodiscard]] std::expected<std::filesystem::path, std::string> find_tool(
    const std::optional<std::string>& explicit_path,
    std::span<const std::string_view> candidates,
    std::span<const std::filesystem::path> extra_paths = {});

[[nodiscard]] std::expected<ProcessResult, std::string> run_tool(
    const std::vector<std::string>& cmd,
    const std::optional<std::filesystem::path>& cwd = std::nullopt,
    const std::optional<std::string>& stdin_text = std::nullopt,
    bool check = true);

[[nodiscard]] std::expected<std::filesystem::path, std::string> create_temp_dir(
    std::string_view prefix, const std::optional<std::filesystem::path>& base_dir = std::nullopt);

/// Set CreationTime, LastAccessTime, and LastWriteTime (UTC) on a file or directory.
[[nodiscard]] std::expected<void, std::string> set_path_timestamps_utc(
    const std::filesystem::path& path, std::uint64_t windows_filetime_utc);

} // namespace uefiseven_iso
