#include "log/logger.h"

#include <spdlog/sinks/rotating_file_sink.h>
#include <spdlog/sinks/stdout_color_sinks.h>
#include <spdlog/spdlog.h>

#include <cstddef>
#include <exception>
#include <filesystem>
#include <memory>
#include <vector>

namespace mgkl {
namespace {

constexpr size_t kLogFileBytes = 10 * 1024 * 1024;
constexpr size_t kLogFileCount = 5;

}  // namespace

bool InitLogging(
    const std::string& log_file,
    std::string* err
) {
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
    spdlog::set_level(spdlog::level::info);
    spdlog::flush_on(spdlog::level::info);
    return true;
  } catch (const std::exception& e) {
    if (err != nullptr) *err = e.what();
    return false;
  }
}

}  // namespace mgkl
