#include "account/account.h"

#include <SQLiteCpp/SQLiteCpp.h>
#include <sodium.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <mutex>

namespace mgkl {
namespace {

constexpr int kIdentityKindEmail = 1;
constexpr int kAccountActive = 0;
constexpr size_t kAuthTokenBytes = 32;

std::string GenNewAuthToken() {
  std::array<unsigned char, kAuthTokenBytes> rand_bytes{};
  randombytes_buf(rand_bytes.data(), rand_bytes.size());

  std::array<char, kAuthTokenBytes * 2 + 1> hex{};
  sodium_bin2hex(hex.data(), hex.size(), rand_bytes.data(), rand_bytes.size());

  return std::string(hex.data(), kAuthTokenBytes * 2);
}

std::string NormalizeEmail(
    std::string_view email
) {
  size_t begin = 0;
  size_t end = email.size();
  while (begin < end && std::isspace(static_cast<unsigned char>(email[begin])) != 0) ++begin;
  while (end > begin && std::isspace(static_cast<unsigned char>(email[end - 1])) != 0) --end;
  if (end - begin < 3 || end - begin > 254) return {};

  std::string normalized(email.substr(begin, end - begin));
  std::transform(normalized.begin(), normalized.end(), normalized.begin(), [](unsigned char c) {
    return static_cast<char>(std::tolower(c));
  });

  const size_t at = normalized.find('@');
  if (at == std::string::npos || at == 0 || at + 1 >= normalized.size()) return {};
  if (normalized.find('@', at + 1) != std::string::npos) return {};
  if (normalized.find(' ') != std::string::npos) return {};
  return normalized;
}

void SetErrorDetail(
    std::string* error_detail,
    const char* message
) {
  if (error_detail != nullptr) *error_detail = message;
}

}  // namespace

AuthCode AccountStore::Login(
    std::string_view email,
    std::string_view passwd,
    int64_t now,
    AuthToken* auth_token,
    std::string* error_detail
) {
  const std::string normalized = NormalizeEmail(email);
  if (normalized.empty() || passwd.empty()) {
    SetErrorDetail(error_detail, "email and passwd are required");
    return AuthCode::kBadRequest;
  }

  Uuid account_uuid;
  std::string passwd_hash;
  int status = 0;
  int64_t verified_at = 0;
  try {
    std::lock_guard<std::mutex> lock(db_->mutex());
    SQLite::Statement query(
        db_->db(),
        "SELECT a.uuid, a.status, i.verified_at, c.password_hash "
        "FROM account_identity i "
        "JOIN account a ON a.uuid = i.account_uuid "
        "JOIN account_credential c ON c.account_uuid = a.uuid "
        "WHERE i.kind = ? AND i.normalized = ?"
    );
    query.bind(1, kIdentityKindEmail);
    query.bind(2, normalized);
    if (!query.executeStep()) {
      SetErrorDetail(error_detail, "unknown identity or passwd");
      return AuthCode::kBadCredentials;
    }

    const std::optional<Uuid> stored_uuid = ColumnUuid(query.getColumn(0));
    if (!stored_uuid.has_value()) {
      SetErrorDetail(error_detail, "account has no uuid");
      return AuthCode::kStorageFailed;
    }
    account_uuid = *stored_uuid;
    status = query.getColumn(1).getInt();
    verified_at = query.getColumn(2).getInt64();
    passwd_hash = query.getColumn(3).getString();
  } catch (const SQLite::Exception& e) {
    SetErrorDetail(error_detail, e.what());
    return AuthCode::kStorageFailed;
  }

  if (status != kAccountActive) {
    SetErrorDetail(error_detail, "account is banned");
    return AuthCode::kAccountDisabled;
  }
  if (verified_at <= 0) {
    SetErrorDetail(error_detail, "identity is not verified");
    return AuthCode::kIdentityNotVerified;
  }
  if (crypto_pwhash_str_verify(passwd_hash.c_str(), passwd.data(), passwd.size()) != 0) {
    SetErrorDetail(error_detail, "unknown identity or passwd");
    return AuthCode::kBadCredentials;
  }

  const std::string token = GenNewAuthToken();

  try {
    std::lock_guard<std::mutex> lock(db_->mutex());
    SQLite::Database& db = db_->db();
    SQLite::Transaction transaction(db);

    {
      SQLite::Statement drop(db, "DELETE FROM auth_token WHERE account_uuid = ?");
      BindUuid(&drop, 1, account_uuid);
      drop.exec();
    }
    {
      SQLite::Statement insert(
          db,
          "INSERT INTO auth_token(token, account_uuid, issued_at, expires_at) "
          "VALUES (?, ?, ?, ?)"
      );
      insert.bind(1, token);
      BindUuid(&insert, 2, account_uuid);
      insert.bind(3, now);
      insert.bind(4, now + kAuthTokenLifetimeSeconds);
      insert.exec();
    }
    {
      SQLite::Statement touch(db, "UPDATE account SET last_login_at = ? WHERE uuid = ?");
      touch.bind(1, now);
      BindUuid(&touch, 2, account_uuid);
      touch.exec();
    }

    transaction.commit();
  } catch (const SQLite::Exception& e) {
    SetErrorDetail(error_detail, e.what());
    return AuthCode::kStorageFailed;
  }

  auth_token->token = token;
  auth_token->account_uuid = account_uuid;
  auth_token->expires_at = now + kAuthTokenLifetimeSeconds;
  return AuthCode::kOk;
}

AuthCode AccountStore::Resume(
    std::string_view token,
    int64_t now,
    AuthToken* auth_token
) {
  if (token.empty()) return AuthCode::kBadRequest;
  try {
    std::lock_guard<std::mutex> lock(db_->mutex());
    SQLite::Database& db = db_->db();
    SQLite::Transaction transaction(db);

    Uuid account_uuid;
    int64_t expires_at = 0;
    {
      SQLite::Statement query(
          db, "SELECT account_uuid, expires_at FROM auth_token WHERE token = ?"
      );
      query.bind(1, std::string(token));
      if (!query.executeStep()) return AuthCode::kAuthTokenRejected;
      const std::optional<Uuid> stored_uuid = ColumnUuid(query.getColumn(0));
      if (!stored_uuid.has_value()) return AuthCode::kStorageFailed;
      account_uuid = *stored_uuid;
      expires_at = query.getColumn(1).getInt64();
    }

    if (expires_at <= now) {
      SQLite::Statement drop(db, "DELETE FROM auth_token WHERE token = ?");
      drop.bind(1, std::string(token));
      drop.exec();
      transaction.commit();
      return AuthCode::kAuthTokenRejected;
    }

    const std::string next_token = GenNewAuthToken();

    {
      SQLite::Statement drop(db, "DELETE FROM auth_token WHERE account_uuid = ?");
      BindUuid(&drop, 1, account_uuid);
      drop.exec();
    }
    {
      SQLite::Statement insert(
          db,
          "INSERT INTO auth_token(token, account_uuid, issued_at, expires_at) "
          "VALUES (?, ?, ?, ?)"
      );
      insert.bind(1, next_token);
      BindUuid(&insert, 2, account_uuid);
      insert.bind(3, now);
      insert.bind(4, expires_at);
      insert.exec();
    }

    transaction.commit();
    auth_token->token = next_token;
    auth_token->account_uuid = account_uuid;
    auth_token->expires_at = expires_at;
    return AuthCode::kOk;
  } catch (const SQLite::Exception&) {
    return AuthCode::kStorageFailed;
  }
}

AuthCode AccountStore::Heartbeat(
    std::string_view token,
    int64_t now,
    int64_t* expires_at
) {
  if (token.empty()) return AuthCode::kBadRequest;
  try {
    std::lock_guard<std::mutex> lock(db_->mutex());
    SQLite::Database& db = db_->db();

    {
      SQLite::Statement query(db, "SELECT expires_at FROM auth_token WHERE token = ?");
      query.bind(1, std::string(token));
      if (!query.executeStep()) return AuthCode::kAuthTokenRejected;
      const int64_t stored_expiry = query.getColumn(0).getInt64();
      if (stored_expiry <= now) {
        SQLite::Statement drop(db, "DELETE FROM auth_token WHERE token = ?");
        drop.bind(1, std::string(token));
        drop.exec();
        return AuthCode::kAuthTokenRejected;
      }
      *expires_at = stored_expiry;
    }
    return AuthCode::kOk;
  } catch (const SQLite::Exception&) {
    return AuthCode::kStorageFailed;
  }
}

AuthCode AccountStore::Logout(
    std::string_view token
) {
  if (token.empty()) return AuthCode::kBadRequest;
  try {
    std::lock_guard<std::mutex> lock(db_->mutex());
    SQLite::Statement drop(db_->db(), "DELETE FROM auth_token WHERE token = ?");
    drop.bind(1, std::string(token));
    drop.exec();
    return AuthCode::kOk;
  } catch (const SQLite::Exception&) {
    return AuthCode::kStorageFailed;
  }
}

}  // namespace mgkl
