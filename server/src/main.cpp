#include <sodium.h>
#include <spdlog/spdlog.h>

#include <charconv>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#ifdef _WIN32
#include <winsock2.h>
#endif

#include "account/account.h"
#include "log/logger.h"
#include "mail/mail.h"
#include "net/server.h"
#include "role/level_curve.h"
#include "role/role.h"
#include "role/zone_config.h"
#include "store/database.h"
#include "store/schema.h"
#include "store/uuid.h"

namespace {

struct LimitOverride {
  std::string name;
  int limit = 0;
  int64_t window_seconds = 0;
};

struct Options {
  uint16_t port = 12400;
  std::string bind_addr = "0.0.0.0";
  std::string db_path = "pkq-ng.db";
  std::string zones_path = "config/zones.conf";
  std::string level_curve_path = "config/role_level_exp.conf";
  std::string log_file = "logs/pkq-ng.log";
  std::string log_level = "info";
  std::string revoke_account;
  int token_cleanup_seconds = 60;
  int stats_interval_seconds = 60;
  int token_lifetime_days = 30;
  std::vector<LimitOverride> limits;
  mgkl::MailConfig mail;
};

int ParseInt(
    const std::string& text,
    bool* ok
) {
  int value = 0;
  const char* begin = text.data();
  const char* end = begin + text.size();
  const auto parsed = std::from_chars(begin, end, value);
  *ok = parsed.ec == std::errc() && parsed.ptr == end;
  return value;
}

int64_t ParseInt64(
    const std::string& text,
    bool* ok
) {
  int64_t value = 0;
  const char* begin = text.data();
  const char* end = begin + text.size();
  const auto parsed = std::from_chars(begin, end, value);
  *ok = parsed.ec == std::errc() && parsed.ptr == end;
  return value;
}

bool ParsePort(
    const std::string& text,
    uint16_t* port
) {
  bool ok = false;
  const int value = ParseInt(text, &ok);
  if (!ok || value <= 0 || value > 65535) return false;
  *port = static_cast<uint16_t>(value);
  return true;
}

// --limit takes `name=max/seconds`, e.g. `--limit login-ip=5/60`.
LimitOverride ParseLimit(
    const std::string& text
) {
  LimitOverride override;
  const size_t equals = text.find('=');
  const size_t slash = text.find('/', equals == std::string::npos ? 0 : equals);
  if (equals == std::string::npos || slash == std::string::npos || slash < equals) {
    std::fprintf(stderr, "--limit needs name=max/seconds, got '%s'\n", text.c_str());
    std::exit(2);
  }
  bool ok = false;
  override.name = text.substr(0, equals);
  override.limit = ParseInt(text.substr(equals + 1, slash - equals - 1), &ok);
  if (!ok || override.limit <= 0) {
    std::fprintf(stderr, "--limit has a bad max in '%s'\n", text.c_str());
    std::exit(2);
  }
  override.window_seconds = ParseInt64(text.substr(slash + 1), &ok);
  if (!ok || override.window_seconds <= 0) {
    std::fprintf(stderr, "--limit has a bad window in '%s'\n", text.c_str());
    std::exit(2);
  }
  return override;
}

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
      if (!ParsePort(value, &options.port)) {
        std::fprintf(stderr, "--port needs 1..65535\n");
        std::exit(2);
      }
    } else if (flag == "--bind" && next(&value)) {
      options.bind_addr = value;
    } else if (flag == "--db" && next(&value)) {
      options.db_path = value;
    } else if (flag == "--zones" && next(&value)) {
      options.zones_path = value;
    } else if (flag == "--level-curve" && next(&value)) {
      options.level_curve_path = value;
    } else if (flag == "--log-file" && next(&value)) {
      options.log_file = value;
    } else if (flag == "--log-level" && next(&value)) {
      options.log_level = value;
    } else if (flag == "--stats-interval" && next(&value)) {
      bool ok = false;
      options.stats_interval_seconds = ParseInt(value, &ok);
      if (!ok || options.stats_interval_seconds < 0) {
        std::fprintf(stderr, "--stats-interval needs a non-negative number\n");
        std::exit(2);
      }
    } else if (flag == "--token-lifetime-days" && next(&value)) {
      bool ok = false;
      options.token_lifetime_days = ParseInt(value, &ok);
      if (!ok || options.token_lifetime_days <= 0) {
        std::fprintf(stderr, "--token-lifetime-days needs a positive number\n");
        std::exit(2);
      }
    } else if (flag == "--limit" && next(&value)) {
      options.limits.push_back(ParseLimit(value));
    } else if (flag == "--token-cleanup-seconds" && next(&value)) {
      bool ok = false;
      options.token_cleanup_seconds = ParseInt(value, &ok);
      if (!ok || options.token_cleanup_seconds < 0) {
        std::fprintf(stderr, "--token-cleanup-seconds needs a non-negative number\n");
        std::exit(2);
      }
    } else if (flag == "--revoke-account" && next(&value)) {
      options.revoke_account = value;
    } else if (flag == "--mail-host" && next(&value)) {
      options.mail.host = value;
    } else if (flag == "--mail-port" && next(&value)) {
      if (!ParsePort(value, &options.mail.port)) {
        std::fprintf(stderr, "--mail-port needs 1..65535\n");
        std::exit(2);
      }
    } else if (flag == "--mail-from" && next(&value)) {
      options.mail.from = value;
    } else if (flag == "--mail-user" && next(&value)) {
      options.mail.user = value;
    } else if (flag == "--mail-passwd" && next(&value)) {
      options.mail.passwd = value;
    } else if (flag == "--help" || flag == "-h") {
      std::printf(
          "usage: pkq-ng [--port N] [--bind ADDR] [--db PATH] [--zones PATH]\n"
          "              [--level-curve PATH] [--log-file PATH]\n"
          "              [--log-level trace|debug|info|warn|error|critical]\n"
          "              [--token-cleanup-seconds N] [--stats-interval N]\n"
          "              [--token-lifetime-days N] [--limit NAME=MAX/SECONDS]...\n"
          "              [--revoke-account UUID]\n"
          "              [--mail-host HOST] [--mail-port N] [--mail-from ADDR]\n"
          "              [--mail-user USER] [--mail-passwd PASSWD]\n"
      );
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

  if (!mgkl::InitLogging(options.log_file, options.log_level, &error)) {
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

  mgkl::AccountStore accounts(&db);
  accounts.SetTokenLifetimeSeconds(
      static_cast<int64_t>(options.token_lifetime_days) * 24 * 60 * 60
  );
  if (!options.revoke_account.empty()) {
    const std::optional<mgkl::Uuid> account_uuid = mgkl::Uuid::FromHex(options.revoke_account);
    if (!account_uuid.has_value()) {
      spdlog::critical("--revoke-account needs a 32 character hex uuid");
      return 1;
    }
    const int removed = accounts.RevokeAccount(*account_uuid);
    std::printf("revoked %d token(s)\n", removed);
    return 0;
  }

  mgkl::ZoneConfig zones;
  if (!zones.Load(options.zones_path, &error)) {
    spdlog::critical("zones: {}", error);
    return 1;
  }

  mgkl::LevelCurve levels;
  if (!levels.Load(options.level_curve_path, &error)) {
    spdlog::critical("level curve: {}", error);
    return 1;
  }

  mgkl::RoleStore roles(&db);
  mgkl::Mailer mailer(options.mail);
  auto server = std::make_shared<mgkl::Server>(
      &accounts,
      &roles,
      &zones,
      &levels,
      &mailer,
      options.token_cleanup_seconds,
      options.stats_interval_seconds
  );
  for (const LimitOverride& limit : options.limits) {
    if (!server->ConfigureLimit(limit.name, limit.limit, limit.window_seconds)) {
      spdlog::critical("--limit: unknown name '{}'", limit.name);
      return 1;
    }
  }
  if (!server->Start(options.port, options.bind_addr, &error)) {
    spdlog::critical("listen: {}", error);
    return 1;
  }

  spdlog::info(
      "[ng] db={} zones={} level_curve={} max_level={} listening on {}:{} log={} "
      "level={} token_days={} stats_interval={} mail={}",
      options.db_path,
      options.zones_path,
      options.level_curve_path,
      levels.max_level(),
      options.bind_addr,
      server->port(),
      options.log_file,
      options.log_level,
      options.token_lifetime_days,
      options.stats_interval_seconds,
      mailer.enabled() ? options.mail.host : "off"
  );
  server->Run();
  spdlog::shutdown();
  return 0;
}
