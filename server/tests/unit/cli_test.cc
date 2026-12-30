#include "cli.h"

#include <gtest/gtest.h>

#include <array>

namespace {

using mkgl::pkqgo::server::CliAction;
using mkgl::pkqgo::server::ParseCli;

TEST(CliTest, VersionIsNotEmpty) {
  EXPECT_FALSE(mkgl::pkqgo::server::kVersion.empty());
}

TEST(CliTest, NoArgumentsShowsHelp) {
  std::array<const char*, 1> argv = {"pkqgo-server"};
  const mkgl::pkqgo::server::CliOptions options = ParseCli(1, argv.data());
  EXPECT_EQ(options.action, CliAction::kShowHelp);
  EXPECT_TRUE(options.error.empty());
}

TEST(CliTest, VersionFlag) {
  std::array<const char*, 2> argv = {"pkqgo-server", "--version"};
  const mkgl::pkqgo::server::CliOptions options = ParseCli(2, argv.data());
  EXPECT_EQ(options.action, CliAction::kShowVersion);
  EXPECT_TRUE(options.error.empty());
}

TEST(CliTest, HelpFlag) {
  std::array<const char*, 2> argv = {"pkqgo-server", "--help"};
  const mkgl::pkqgo::server::CliOptions options = ParseCli(2, argv.data());
  EXPECT_EQ(options.action, CliAction::kShowHelp);
  EXPECT_TRUE(options.error.empty());
}

TEST(CliTest, UnknownFlagIsInvalid) {
  std::array<const char*, 2> argv = {"pkqgo-server", "--bogus"};
  const mkgl::pkqgo::server::CliOptions options = ParseCli(2, argv.data());
  EXPECT_EQ(options.action, CliAction::kInvalid);
  EXPECT_FALSE(options.error.empty());
}

TEST(CliTest, ExtraArgumentsAreInvalid) {
  std::array<const char*, 3> argv = {"pkqgo-server", "--version", "extra"};
  const mkgl::pkqgo::server::CliOptions options = ParseCli(3, argv.data());
  EXPECT_EQ(options.action, CliAction::kInvalid);
  EXPECT_FALSE(options.error.empty());
}
}  // namespace
