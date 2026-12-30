#include "cli.h"

#include <iostream>

int main(
    int argc,
    char** argv
) {
  const mkgl::pkqgo::server::CliOptions options =
      mkgl::pkqgo::server::ParseCli(argc, argv);
  switch (options.action) {
    case mkgl::pkqgo::server::CliAction::kShowVersion:
      std::cout << mkgl::pkqgo::server::kVersion << '\n';
      return std::cout.good() ? 0 : 1;
    case mkgl::pkqgo::server::CliAction::kShowHelp:
      std::cout << mkgl::pkqgo::server::Usage() << '\n';
      return std::cout.good() ? 0 : 1;
    case mkgl::pkqgo::server::CliAction::kInvalid:
      std::cerr << "pkqgo-server: " << options.error << '\n'
                << mkgl::pkqgo::server::Usage() << '\n';
      return std::cerr.good() ? 2 : 1;
  }
  return 2;
}
