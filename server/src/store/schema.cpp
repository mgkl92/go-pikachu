#include "store/schema.h"

#include <SQLiteCpp/SQLiteCpp.h>

#include <mutex>

#include "store/database.h"

namespace mgkl {
namespace {

constexpr int kSchemaVersion = 3;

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
    "  created_at INTEGER NOT NULL,"
    "  UNIQUE(account_uuid, zone_id))";

constexpr const char* kCreateAuthToken =
    "CREATE TABLE auth_token("
    "  token TEXT PRIMARY KEY NOT NULL,"
    "  account_uuid BLOB NOT NULL UNIQUE REFERENCES account(uuid),"
    "  issued_at INTEGER NOT NULL,"
    "  expires_at INTEGER NOT NULL)";

// One pending registration per identity. `secret_hash` is a BLAKE2b digest of
// the mailed code; an empty hash marks a cooldown row for an identity that
// already exists. `attempts` bounds wrong-code guessing.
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
      db.exec("PRAGMA user_version=3");
      transaction.commit();
      return true;
    }

    if (version == 1) {
      SQLite::Transaction transaction(db);
      db.exec("ALTER TABLE ticket RENAME TO auth_token");
      transaction.commit();
    }

    // Version 2 already has the account, identity, credential, role and token
    // tables; only the pending-registration table is new.
    SQLite::Transaction transaction(db);
    db.exec(kCreateVerification);
    db.exec("PRAGMA user_version=3");
    transaction.commit();
    return true;
  } catch (const SQLite::Exception& e) {
    *err = e.what();
    return false;
  }
}

}  // namespace mgkl
