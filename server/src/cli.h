#ifndef PKQGO_SERVER_SRC_CLI_H_
#define PKQGO_SERVER_SRC_CLI_H_

#include <string_view>

#ifndef PKQGO_SERVER_VERSION
#error "PKQGO_SERVER_VERSION must be provided by the build"
#endif

namespace mkgl::pkqgo::server {

inline constexpr std::string_view kVersion = PKQGO_SERVER_VERSION;

enum class CliAction {
  kShowHelp,
  kShowVersion,
  kInvalid,
};

struct CliOptions {
  CliAction action = CliAction::kInvalid;
  std::string_view error;
};

// Parses command-line arguments without touching global state.
CliOptions ParseCli(
    int argc,
    const char* const* argv
);

// Returns the one-line usage text without a trailing newline.
std::string_view Usage();

}  // namespace mkgl::pkqgo::server

#endif  // PKQGO_SERVER_SRC_CLI_H_
