#include "store/schema.h"

#include <SQLiteCpp/SQLiteCpp.h>

#include <mutex>

#include "store/database.h"

namespace mgkl {
namespace {

constexpr int kSchemaVersion = 6;

constexpr const char* kCreateAccount =
    "CREATE TABLE account("
    "  uuid BLOB PRIMARY KEY NOT NULL,"
    "  status INTEGER NOT NULL DEFAULT 0,"
    "  created_at INTEGER NOT NULL,"
    "  last_login_at INTEGER NOT NULL DEFAULT 0)";

constexpr const char* kCreateIdentity =
    "CREATE TABLE account_identity("
    "  uuid BLOB PRIMARY KEY NOT NULL,"
    "  account_uuid BLOB NOT NULL REFERENCES account(uuid),"
    "  kind INTEGER NOT NULL,"
    "  normalized TEXT NOT NULL,"
    "  verified_at INTEGER NOT NULL,"
    "  UNIQUE(kind, normalized))";

constexpr const char* kCreateCredential =
    "CREATE TABLE account_credential("
    "  account_uuid BLOB PRIMARY KEY NOT NULL REFERENCES account(uuid),"
    "  password_hash TEXT NOT NULL,"
    "  updated_at INTEGER NOT NULL)";

constexpr const char* kCreateRole =
    "CREATE TABLE role("
    "  uuid BLOB PRIMARY KEY NOT NULL,"
    "  account_uuid BLOB NOT NULL REFERENCES account(uuid),"
    "  zone_id INTEGER NOT NULL,"
    "  name TEXT NOT NULL,"
    "  level INTEGER NOT NULL DEFAULT 1,"
    "  exp INTEGER NOT NULL DEFAULT 0,"
    "  gold INTEGER NOT NULL DEFAULT 0,"
    "  diamond INTEGER NOT NULL DEFAULT 0,"
    "  energy INTEGER NOT NULL DEFAULT 120,"
    "  vip_level INTEGER NOT NULL DEFAULT 0,"
    "  reputation INTEGER NOT NULL DEFAULT 0,"
    "  created_at INTEGER NOT NULL,"
    "  UNIQUE(account_uuid, zone_id))";

// One row per homeland building the client draws; `kind` is the shipped server
// build type (1 任务大厅, 2 种植园, 3 魔藤). A missing row means unbuilt.
constexpr const char* kCreateRoleBuilding =
    "CREATE TABLE role_building("
    "  role_uuid BLOB NOT NULL REFERENCES role(uuid),"
    "  kind INTEGER NOT NULL,"
    "  level INTEGER NOT NULL DEFAULT 1,"
    "  PRIMARY KEY(role_uuid, kind))";

constexpr const char* kCreateAuthToken =
    "CREATE TABLE auth_token("
    "  token_hash TEXT PRIMARY KEY NOT NULL,"
    "  account_uuid BLOB NOT NULL UNIQUE REFERENCES account(uuid),"
    "  issued_at INTEGER NOT NULL,"
    "  expires_at INTEGER NOT NULL)";

// One pending verification per identity and kind (1 = registration, 2 =
// passwd reset). `secret_hash` is a BLAKE2b digest of the mailed code; an empty
// hash marks a cooldown row for an address whose existence must stay hidden.
// `attempts` bounds wrong-code guessing.
constexpr const char* kCreateVerification =
    "CREATE TABLE account_verification("
    "  kind INTEGER NOT NULL,"
    "  normalized TEXT NOT NULL,"
    "  secret_hash TEXT NOT NULL,"
    "  created_at INTEGER NOT NULL,"
    "  expires_at INTEGER NOT NULL,"
    "  last_sent_at INTEGER NOT NULL,"
    "  attempts INTEGER NOT NULL DEFAULT 0,"
    "  PRIMARY KEY(kind, normalized))";

void CreateBaseTables(
    SQLite::Database& db
) {
  // The pre-rewrite schema used integer ids and a single role per account.
  // There is no honest mapping to UUID identities, so the rewrite starts from
  // empty tables.
  db.exec("DROP TABLE IF EXISTS auth_token");
  db.exec("DROP TABLE IF EXISTS ticket");
  db.exec("DROP TABLE IF EXISTS role");
  db.exec("DROP TABLE IF EXISTS account_identity");
  db.exec("DROP TABLE IF EXISTS account_credential");
  db.exec("DROP TABLE IF EXISTS account_verification");
  db.exec("DROP TABLE IF EXISTS account");

  db.exec(kCreateAccount);
  db.exec(kCreateIdentity);
  db.exec(kCreateCredential);
  db.exec(kCreateRole);
  db.exec(kCreateRoleBuilding);
  db.exec(kCreateAuthToken);
}

}  // namespace

bool Migrate(
    Database* database,
    std::string* err
) {
  try {
    std::lock_guard<std::mutex> lock(database->mutex());
    SQLite::Database& db = database->db();

    const int version = db.execAndGet("PRAGMA user_version").getInt();
    if (version > kSchemaVersion) {
      *err = "database schema is newer than this server";
      return false;
    }
    if (version == kSchemaVersion) return true;

    if (version == 0) {
      SQLite::Transaction transaction(db);
      CreateBaseTables(db);
      db.exec(kCreateVerification);
      db.exec("PRAGMA user_version=6");
      transaction.commit();
      return true;
    }

    SQLite::Transaction transaction(db);
    if (version == 1) db.exec("ALTER TABLE ticket RENAME TO auth_token");
    if (version < 3) db.exec(kCreateVerification);
    if (version < 4) {
      // Tokens were stored in plaintext before v4. There is no safe way to turn
      // them into hashes without keeping the raw value, so the migration drops
      // every token and forces a fresh login.
      db.exec("DROP TABLE IF EXISTS auth_token");
      db.exec(kCreateAuthToken);
    }
    if (version < 5) {
      db.exec("ALTER TABLE role ADD COLUMN reputation INTEGER NOT NULL DEFAULT 0");
    }
    if (version < 6) {
      // Backfill the three drawn buildings at level 1 for roles that predate the
      // table, so an existing town does not turn into unbuilt plots.
      db.exec(kCreateRoleBuilding);
      for (const int kind : {1, 2, 3}) {
        db.exec(
            "INSERT OR IGNORE INTO role_building(role_uuid, kind, level) "
            "SELECT uuid, " + std::to_string(kind) + ", 1 FROM role"
        );
      }
    }
    db.exec("PRAGMA user_version=6");
    transaction.commit();
    return true;
  } catch (const SQLite::Exception& e) {
    *err = e.what();
    return false;
  }
}

}  // namespace mgkl
