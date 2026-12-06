#ifndef MGKL_PKQGO_LOG_LOGGER_H_
#define MGKL_PKQGO_LOG_LOGGER_H_

#include <string>

namespace mgkl {

// Installs the process-wide spdlog logger. Logs go to stdout and to a rotating
// file; returns false when the log directory or file cannot be opened or the
// level name is unknown.
bool InitLogging(
    const std::string& log_file,
    const std::string& level,
    std::string* err
);

}  // namespace mgkl

#endif  // MGKL_PKQGO_LOG_LOGGER_H_
