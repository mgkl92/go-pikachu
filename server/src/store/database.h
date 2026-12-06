// SQLite connection context built on SQLiteCpp.
//
// SQLiteCpp does not support SQLite's serialized mode: one connection must not
// be used by two threads at once. Stores therefore share this mutex and hold it
// across read-then-write sequences, including transactions.
#ifndef MGKL_PKQGO_STORE_DATABASE_H_
#define MGKL_PKQGO_STORE_DATABASE_H_

#include <memory>
#include <mutex>
#include <string>
#include <string_view>

namespace SQLite {
class Database;
}  // namespace SQLite

namespace mgkl {

class Database {
 public:
  Database();
  ~Database();
  Database(
      const Database&
  ) = delete;
  Database& operator=(
      const Database&
  ) = delete;

  bool Open(
      const std::string& path,
      std::string* err
  );
  bool Exec(
      std::string_view sql,
      std::string* err
  );

  [[nodiscard]] SQLite::Database& db();
  [[nodiscard]] std::mutex& mutex() {
    return mutex_;
  }

 private:
  std::unique_ptr<SQLite::Database> db_;
  std::mutex mutex_;
};

}  // namespace mgkl

#endif  // MGKL_PKQGO_STORE_DATABASE_H_
