#include <sodium.h>
#include <spdlog/spdlog.h>

#include <cstdio>
#include <cstdlib>
#include <string>

#ifdef _WIN32
#include <winsock2.h>
#endif

#include "account/account.h"
#include "log/logger.h"
#include "net/server.h"
#include "role/role.h"
#include "role/zone_config.h"
#include "store/database.h"
#include "store/schema.h"

namespace {

struct Options {
  uint16_t port = 12400;
  std::string db_path = "pkq-ng.db";
  std::string zones_path = "config/zones.conf";
  std::string log_file = "logs/pkq-ng.log";
};

Options ParseOptions(
    int argc,
    char** argv
) {
  Options options;
  for (int i = 1; i < argc; ++i) {
    const std::string flag = argv[i];
    const auto next = [&](std::string* value) {
      if (i + 1 >= argc) return false;
      *value = argv[++i];
      return true;
    };
    std::string value;
    if (flag == "--port" && next(&value)) {
      options.port = static_cast<uint16_t>(std::stoi(value));
    } else if (flag == "--db" && next(&value)) {
      options.db_path = value;
    } else if (flag == "--zones" && next(&value)) {
      options.zones_path = value;
    } else if (flag == "--log-file" && next(&value)) {
      options.log_file = value;
    } else if (flag == "--help" || flag == "-h") {
      std::printf("usage: pkq-ng [--port N] [--db PATH] [--zones PATH] [--log-file PATH]\n");
      std::exit(0);
    }
  }
  return options;
}

}  // namespace

int main(
    int argc,
    char** argv
) {
  const Options options = ParseOptions(argc, argv);
  std::string error;

  if (!mgkl::InitLogging(options.log_file, &error)) {
    std::fprintf(stderr, "logging: %s\n", error.c_str());
    return 1;
  }

  if (sodium_init() < 0) {
    spdlog::critical("sodium_init failed");
    return 1;
  }

#ifdef _WIN32
  WSADATA wsa{};
  if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
    spdlog::critical("WSAStartup failed");
    return 1;
  }
#endif

  mgkl::Database db;
  if (!db.Open(options.db_path, &error)) {
    spdlog::critical("db: {}", error);
    return 1;
  }
  if (!mgkl::Migrate(&db, &error)) {
    spdlog::critical("schema: {}", error);
    return 1;
  }

  mgkl::ZoneConfig zones;
  if (!zones.Load(options.zones_path, &error)) {
    spdlog::critical("zones: {}", error);
    return 1;
  }

  mgkl::AccountStore accounts(&db);
  mgkl::RoleStore roles(&db);
  mgkl::Server server(&accounts, &roles, &zones);
  if (!server.Start(options.port, &error)) {
    spdlog::critical("listen: {}", error);
    return 1;
  }

  spdlog::info(
      "[ng] db={} zones={} listening on {} log={}",
      options.db_path,
      options.zones_path,
      server.port(),
      options.log_file
  );
  server.Run();
  spdlog::shutdown();
  return 0;
}
