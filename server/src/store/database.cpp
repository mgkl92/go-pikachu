#include "store/database.h"

#include <SQLiteCpp/SQLiteCpp.h>

#include <cassert>

namespace mgkl {

Database::Database() = default;

Database::~Database() = default;

bool Database::Open(
    const std::string& path,
    std::string* err
) {
  try {
    db_ = std::make_unique<SQLite::Database>(
        path, SQLite::OPEN_READWRITE | SQLite::OPEN_CREATE, 5000
    );
    db_->exec("PRAGMA journal_mode=WAL");
    db_->exec("PRAGMA foreign_keys=ON");
    return true;
  } catch (const SQLite::Exception& e) {
    db_.reset();
    *err = e.what();
    return false;
  }
}

bool Database::Exec(
    std::string_view sql,
    std::string* err
) {
  if (db_ == nullptr) {
    *err = "database is not open";
    return false;
  }
  try {
    db_->exec(std::string(sql));
    return true;
  } catch (const SQLite::Exception& e) {
    *err = e.what();
    return false;
  }
}

SQLite::Database& Database::db() {
  assert(db_ != nullptr);
  return *db_;
}

}  // namespace mgkl
