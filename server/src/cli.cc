#include "cli.h"

namespace mkgl::pkqgo::server {

CliOptions ParseCli(
    int argc,
    const char* const* argv
) {
  if (argc <= 1) {
    return {CliAction::kShowHelp, {}};
  }
  if (argc > 2) {
    return {CliAction::kInvalid, "expected a single option"};
  }
  if (argv == nullptr || argv[1] == nullptr) {
    return {CliAction::kInvalid, "missing option"};
  }
  const std::string_view argument = argv[1];
  if (argument == "--version") {
    return {CliAction::kShowVersion, {}};
  }
  if (argument == "--help" || argument == "-h") {
    return {CliAction::kShowHelp, {}};
  }
  return {CliAction::kInvalid, "unknown option"};
}

std::string_view Usage() {
  return "usage: pkqgo-server [--help|--version]";
}

}  // namespace mkgl::pkqgo::server
