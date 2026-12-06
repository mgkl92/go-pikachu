#include "log/logger.h"

#include <spdlog/sinks/rotating_file_sink.h>
#include <spdlog/sinks/stdout_color_sinks.h>
#include <spdlog/spdlog.h>

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <exception>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace mgkl {
namespace {

constexpr size_t kLogFileBytes = 10 * 1024 * 1024;
constexpr size_t kLogFileCount = 5;

}  // namespace

bool InitLogging(
    const std::string& log_file,
    const std::string& level,
    std::string* err
) {
  std::string lowered = level;
  std::transform(lowered.begin(), lowered.end(), lowered.begin(), [](unsigned char c) {
    return static_cast<char>(std::tolower(c));
  });
  const spdlog::level::level_enum parsed = spdlog::level::from_str(lowered);
  if (parsed == spdlog::level::off && lowered != "off") {
    if (err != nullptr) *err = "unknown log level: " + level;
    return false;
  }
  try {
    const std::filesystem::path path(log_file);
    if (path.has_parent_path()) {
      std::filesystem::create_directories(path.parent_path());
    }

    auto console_sink = std::make_shared<spdlog::sinks::stdout_color_sink_mt>();
    auto file_sink = std::make_shared<spdlog::sinks::rotating_file_sink_mt>(
        log_file, kLogFileBytes, kLogFileCount
    );

    std::vector<spdlog::sink_ptr> sinks{console_sink, file_sink};
    auto logger = std::make_shared<spdlog::logger>("pkq-ng", sinks.begin(), sinks.end());
    spdlog::set_default_logger(logger);
    spdlog::set_pattern("[%Y-%m-%d %H:%M:%S.%e] [%^%l%$] %v");
    spdlog::set_level(parsed);
    // Flushing must not follow the verbosity: debug or trace would force a
    // disk and console flush per line.
    spdlog::flush_on(spdlog::level::warn);
    return true;
  } catch (const std::exception& e) {
    if (err != nullptr) *err = e.what();
    return false;
  }
}

}  // namespace mgkl
