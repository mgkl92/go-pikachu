#include "account/account.h"

#include <SQLiteCpp/SQLiteCpp.h>
#include <sodium.h>

#include <array>
#include <cctype>
#include <mutex>

namespace mgkl {
namespace {

constexpr int kIdentityKindEmail = 1;
constexpr int kVerificationKindRegistration = 1;
constexpr int kVerificationKindReset = 2;
constexpr int kAccountActive = 0;
constexpr size_t kAuthTokenBytes = 32;
constexpr size_t kVerificationCodeBytes = 16;
constexpr size_t kVerificationHashHexBytes = 64;
constexpr size_t kVerificationCodeMaxBytes = 64;
constexpr unsigned long long kPasswdOpsLimit = 3;
constexpr size_t kPasswdMemBytes = 64 * 1024 * 1024;

std::string HexEncode(
    const unsigned char* data,
    size_t size
) {
  std::array<char, kAuthTokenBytes * 2 + 1> hex{};
  sodium_bin2hex(hex.data(), hex.size(), data, size);
  return std::string(hex.data(), size * 2);
}

std::string GenNewAuthToken() {
  std::array<unsigned char, kAuthTokenBytes> rand_bytes{};
  randombytes_buf(rand_bytes.data(), rand_bytes.size());
  return HexEncode(rand_bytes.data(), rand_bytes.size());
}

// Only the digest is stored. SHA-256 is enough here because the token itself is
// 256 bits from the CSPRNG; the test suite can recompute it with node:crypto.
std::string HashAuthToken(
    std::string_view token
) {
  std::array<unsigned char, crypto_hash_sha256_BYTES> digest{};
  crypto_hash_sha256(
      digest.data(),
      reinterpret_cast<const unsigned char*>(token.data()),
      token.size()
  );
  return HexEncode(digest.data(), digest.size());
}

std::string GenVerificationCode() {
  std::array<unsigned char, kVerificationCodeBytes> rand_bytes{};
  randombytes_buf(rand_bytes.data(), rand_bytes.size());
  return HexEncode(rand_bytes.data(), rand_bytes.size());
}

// Codes are high-entropy, so a plain BLAKE2b digest is enough: there is no
// dictionary to search. The raw code only lives in the mail and the client.
std::string HashVerificationCode(
    std::string_view code
) {
  std::array<unsigned char, crypto_generichash_BYTES> digest{};
  crypto_generichash(
      digest.data(),
      digest.size(),
      reinterpret_cast<const unsigned char*>(code.data()),
      code.size(),
      nullptr,
      0
  );
  return HexEncode(digest.data(), digest.size());
}

bool HashPasswd(
    std::string_view passwd,
    std::string* encoded
) {
  char hash[crypto_pwhash_STRBYTES] = {};
  if (crypto_pwhash_str(
          hash, passwd.data(), passwd.size(), kPasswdOpsLimit, kPasswdMemBytes
      ) != 0) {
    return false;
  }
  *encoded = hash;
  return true;
}

bool IsAcceptablePasswd(
    std::string_view passwd
) {
  return passwd.size() >= AccountStore::kMinPasswdBytes &&
         passwd.size() <= AccountStore::kMaxPasswdBytes;
}

// A real Argon2id string for a throwaway passwd. Unknown identities are verified
// against it so a login costs the same whether the address exists or not.
const char* DummyPasswdHash() {
  static const std::string hash = [] {
    char encoded[crypto_pwhash_STRBYTES] = {};
    if (crypto_pwhash_str(encoded, "dummy-passwd", 12, kPasswdOpsLimit, kPasswdMemBytes) != 0) {
      return std::string();
    }
    return std::string(encoded);
  }();
  return hash.c_str();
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
  for (char& c : normalized) {
    const unsigned char value = static_cast<unsigned char>(c);
    if (value <= 0x20 || value == 0x7F) return {};
    // Characters that could break an SMTP path or a mail header.
    if (c == '<' || c == '>' || c == ',' || c == ';' || c == '"') return {};
    c = static_cast<char>(std::tolower(value));
  }

  const size_t at = normalized.find('@');
  if (at == std::string::npos || at == 0 || at + 1 >= normalized.size()) return {};
  if (normalized.find('@', at + 1) != std::string::npos) return {};
  return normalized;
}

void SetErrorDetail(
    std::string* error_detail,
    const char* message
) {
  if (error_detail != nullptr) *error_detail = message;
}

// Issues the one token an account may hold. The caller owns the transaction.
void InsertAuthToken(
    SQLite::Database& db,
    const Uuid& account_uuid,
    int64_t now,
    int64_t expires_at,
    AuthToken* auth_token
) {
  const std::string token = GenNewAuthToken();
  SQLite::Statement insert(
      db,
      "INSERT INTO auth_token(token_hash, account_uuid, issued_at, expires_at) "
      "VALUES (?, ?, ?, ?)"
  );
  insert.bind(1, HashAuthToken(token));
  BindUuid(&insert, 2, account_uuid);
  insert.bind(3, now);
  insert.bind(4, expires_at);
  insert.exec();

  auth_token->token = token;
  auth_token->account_uuid = account_uuid;
  auth_token->expires_at = expires_at;
}

}  // namespace

std::string NormalizeIdentityEmail(
    std::string_view email
) {
  return NormalizeEmail(email);
}

AuthCode AccountStore::Authenticate(
    std::string_view email,
    std::string_view passwd,
    int64_t now,
    Uuid* account_uuid,
    std::string* error_detail
) {
  const std::string normalized = NormalizeEmail(email);
  if (normalized.empty() || passwd.empty()) {
    SetErrorDetail(error_detail, "email and passwd are required");
    return AuthCode::kBadRequest;
  }
  // Refuse oversized input before spending Argon2 time on it.
  if (passwd.size() > kMaxPasswdBytes) {
    SetErrorDetail(error_detail, "unknown identity or passwd");
    return AuthCode::kBadCredentials;
  }

  Uuid verified_account_uuid;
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
      // Same work as a real identity, so timing does not leak registration.
      const int ignored =
          crypto_pwhash_str_verify(DummyPasswdHash(), passwd.data(), passwd.size());
      (void)ignored;
      SetErrorDetail(error_detail, "unknown identity or passwd");
      return AuthCode::kBadCredentials;
    }

    const std::optional<Uuid> stored_uuid = ColumnUuid(query.getColumn(0));
    if (!stored_uuid.has_value()) {
      SetErrorDetail(error_detail, "account has no uuid");
      return AuthCode::kStorageFailed;
    }
    verified_account_uuid = *stored_uuid;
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

  // Opportunistic upgrade when libsodium bumps its default parameters.
  if (crypto_pwhash_str_needs_rehash(
          passwd_hash.c_str(), kPasswdOpsLimit, kPasswdMemBytes
      ) == 1) {
    std::string rehashed;
    if (HashPasswd(passwd, &rehashed)) {
      try {
        std::lock_guard<std::mutex> lock(db_->mutex());
        SQLite::Statement update(
            db_->db(),
            "UPDATE account_credential SET password_hash = ?, updated_at = ? "
            "WHERE account_uuid = ?"
        );
        update.bind(1, rehashed);
        update.bind(2, now);
        BindUuid(&update, 3, verified_account_uuid);
        update.exec();
      } catch (const SQLite::Exception&) {
      }
    }
  }

  *account_uuid = verified_account_uuid;
  return AuthCode::kOk;
}

AuthCode AccountStore::IssueToken(
    const Uuid& account_uuid,
    int64_t now,
    AuthToken* auth_token
) {
  AuthToken issued;
  try {
    std::lock_guard<std::mutex> lock(db_->mutex());
    SQLite::Database& db = db_->db();
    SQLite::Transaction transaction(db);

    {
      SQLite::Statement drop(db, "DELETE FROM auth_token WHERE account_uuid = ?");
      BindUuid(&drop, 1, account_uuid);
      drop.exec();
    }
    InsertAuthToken(db, account_uuid, now, now + token_lifetime_seconds_, &issued);
    {
      SQLite::Statement touch(db, "UPDATE account SET last_login_at = ? WHERE uuid = ?");
      touch.bind(1, now);
      BindUuid(&touch, 2, account_uuid);
      touch.exec();
    }

    transaction.commit();
  } catch (const SQLite::Exception&) {
    return AuthCode::kStorageFailed;
  }

  *auth_token = issued;
  return AuthCode::kOk;
}

bool AccountStore::IdentityExists(
    const std::string& normalized
) {
  try {
    std::lock_guard<std::mutex> lock(db_->mutex());
    SQLite::Statement query(
        db_->db(), "SELECT 1 FROM account_identity WHERE kind = ? AND normalized = ?"
    );
    query.bind(1, kIdentityKindEmail);
    query.bind(2, normalized);
    return query.executeStep();
  } catch (const SQLite::Exception&) {
    return false;
  }
}

AuthCode AccountStore::StageVerification(
    int kind,
    const std::string& normalized,
    bool issue_code,
    int64_t now,
    RegistrationTicket* ticket
) {
  try {
    std::lock_guard<std::mutex> lock(db_->mutex());
    SQLite::Database& db = db_->db();

    int64_t last_sent_at = 0;
    {
      SQLite::Statement query(
          db, "SELECT last_sent_at FROM account_verification WHERE kind = ? AND normalized = ?"
      );
      query.bind(1, kind);
      query.bind(2, normalized);
      if (query.executeStep()) last_sent_at = query.getColumn(0).getInt64();
    }
    if (last_sent_at > 0 && now - last_sent_at < kVerificationCooldownSeconds) {
      return AuthCode::kRateLimited;
    }

    std::string code;
    std::string secret_hash;
    int64_t expires_at = 0;
    if (issue_code) {
      code = GenVerificationCode();
      secret_hash = HashVerificationCode(code);
      expires_at = now + kVerificationLifetimeSeconds;
    }

    // A row without a digest only carries the cooldown: it is written for an
    // email that already has an account (registration) or has none (reset).
    SQLite::Statement replace(
        db,
        "INSERT OR REPLACE INTO account_verification"
        "(kind, normalized, secret_hash, created_at, expires_at, last_sent_at, attempts) "
        "VALUES (?, ?, ?, ?, ?, ?, 0)"
    );
    replace.bind(1, kind);
    replace.bind(2, normalized);
    replace.bind(3, secret_hash);
    replace.bind(4, now);
    replace.bind(5, expires_at);
    replace.bind(6, now);
    replace.exec();

    ticket->email = normalized;
    ticket->code = code;
    ticket->expires_at = expires_at;
    return AuthCode::kOk;
  } catch (const SQLite::Exception&) {
    return AuthCode::kStorageFailed;
  }
}

AuthCode AccountStore::BeginRegistration(
    std::string_view email,
    int64_t now,
    RegistrationTicket* ticket,
    RegistrationStart* start
) {
  const std::string normalized = NormalizeEmail(email);
  if (normalized.empty()) return AuthCode::kBadRequest;

  const bool exists = IdentityExists(normalized);
  const AuthCode code = StageVerification(
      kVerificationKindRegistration, normalized, !exists, now, ticket
  );
  if (code != AuthCode::kOk) return code;

  *start = ticket->code.empty() ? RegistrationStart::kAlreadyRegistered
                                : RegistrationStart::kCodeIssued;
  return AuthCode::kOk;
}

AuthCode AccountStore::BeginPasswdReset(
    std::string_view email,
    int64_t now,
    RegistrationTicket* ticket,
    bool* send_code
) {
  const std::string normalized = NormalizeEmail(email);
  if (normalized.empty()) return AuthCode::kBadRequest;

  const bool exists = IdentityExists(normalized);
  const AuthCode code =
      StageVerification(kVerificationKindReset, normalized, exists, now, ticket);
  if (code != AuthCode::kOk) return code;

  *send_code = exists;
  return AuthCode::kOk;
}

void AccountStore::CancelRegistration(
    std::string_view email
) {
  const std::string normalized = NormalizeEmail(email);
  if (normalized.empty()) return;
  DeleteVerification(kVerificationKindRegistration, normalized);
}

void AccountStore::CancelPasswdReset(
    std::string_view email
) {
  const std::string normalized = NormalizeEmail(email);
  if (normalized.empty()) return;
  DeleteVerification(kVerificationKindReset, normalized);
}

AuthCode AccountStore::CheckPending(
    int kind,
    const std::string& normalized,
    std::string_view code,
    int64_t now
) {
  std::string secret_hash;
  int64_t expires_at = 0;
  int attempts = 0;
  try {
    std::lock_guard<std::mutex> lock(db_->mutex());
    SQLite::Statement query(
        db_->db(),
        "SELECT secret_hash, expires_at, attempts FROM account_verification "
        "WHERE kind = ? AND normalized = ?"
    );
    query.bind(1, kind);
    query.bind(2, normalized);
    if (!query.executeStep()) return AuthCode::kVerificationInvalid;
    secret_hash = query.getColumn(0).getString();
    expires_at = query.getColumn(1).getInt64();
    attempts = query.getColumn(2).getInt();
  } catch (const SQLite::Exception&) {
    return AuthCode::kStorageFailed;
  }

  if (secret_hash.size() != kVerificationHashHexBytes) return AuthCode::kVerificationInvalid;
  if (expires_at <= now || attempts >= kVerificationMaxAttempts) {
    DeleteVerification(kind, normalized);
    return AuthCode::kVerificationInvalid;
  }

  const std::string presented = HashVerificationCode(code);
  if (sodium_memcmp(presented.data(), secret_hash.data(), presented.size()) != 0) {
    RecordFailedAttempt(kind, normalized);
    return AuthCode::kVerificationInvalid;
  }
  return AuthCode::kOk;
}

AuthCode AccountStore::CompleteRegistration(
    std::string_view email,
    std::string_view code,
    std::string_view passwd,
    int64_t now,
    AuthToken* auth_token
) {
  const std::string normalized = NormalizeEmail(email);
  if (normalized.empty() || code.empty()) return AuthCode::kBadRequest;
  if (code.size() > kVerificationCodeMaxBytes) return AuthCode::kVerificationInvalid;
  if (!IsAcceptablePasswd(passwd)) return AuthCode::kPasswdPolicy;

  const AuthCode pending = CheckPending(kVerificationKindRegistration, normalized, code, now);
  if (pending != AuthCode::kOk) return pending;

  // Hash outside the database lock: Argon2 is intentionally slow and must not
  // serialize unrelated account work.
  std::string passwd_hash;
  if (!HashPasswd(passwd, &passwd_hash)) return AuthCode::kStorageFailed;

  AuthToken issued;
  try {
    std::lock_guard<std::mutex> lock(db_->mutex());
    SQLite::Database& db = db_->db();
    SQLite::Transaction transaction(db, SQLite::TransactionBehavior::IMMEDIATE);

    {
      // Claim the code. A concurrent verify loses here and cannot create a
      // second account for the same identity.
      SQLite::Statement drop(
          db, "DELETE FROM account_verification WHERE kind = ? AND normalized = ?"
      );
      drop.bind(1, kVerificationKindRegistration);
      drop.bind(2, normalized);
      if (drop.exec() != 1) return AuthCode::kVerificationInvalid;
    }

    const std::optional<Uuid> account_uuid = Uuid::Generate();
    if (!account_uuid.has_value()) return AuthCode::kStorageFailed;

    {
      SQLite::Statement insert(
          db,
          "INSERT INTO account(uuid, status, created_at, last_login_at) VALUES (?, ?, ?, ?)"
      );
      BindUuid(&insert, 1, *account_uuid);
      insert.bind(2, kAccountActive);
      insert.bind(3, now);
      insert.bind(4, now);
      insert.exec();
    }
    {
      const std::optional<Uuid> identity_uuid = Uuid::Generate();
      if (!identity_uuid.has_value()) return AuthCode::kStorageFailed;
      SQLite::Statement insert(
          db,
          "INSERT INTO account_identity(uuid, account_uuid, kind, normalized, verified_at) "
          "VALUES (?, ?, ?, ?, ?)"
      );
      BindUuid(&insert, 1, *identity_uuid);
      BindUuid(&insert, 2, *account_uuid);
      insert.bind(3, kIdentityKindEmail);
      insert.bind(4, normalized);
      insert.bind(5, now);
      insert.exec();
    }
    {
      SQLite::Statement insert(
          db,
          "INSERT INTO account_credential(account_uuid, password_hash, updated_at) "
          "VALUES (?, ?, ?)"
      );
      BindUuid(&insert, 1, *account_uuid);
      insert.bind(2, passwd_hash);
      insert.bind(3, now);
      insert.exec();
    }

    InsertAuthToken(db, *account_uuid, now, now + token_lifetime_seconds_, &issued);
    transaction.commit();
  } catch (const SQLite::Exception&) {
    return AuthCode::kStorageFailed;
  }

  *auth_token = issued;
  return AuthCode::kOk;
}

AuthCode AccountStore::CompletePasswdReset(
    std::string_view email,
    std::string_view code,
    std::string_view new_passwd,
    int64_t now
) {
  const std::string normalized = NormalizeEmail(email);
  if (normalized.empty() || code.empty()) return AuthCode::kBadRequest;
  if (code.size() > kVerificationCodeMaxBytes) return AuthCode::kVerificationInvalid;
  if (!IsAcceptablePasswd(new_passwd)) return AuthCode::kPasswdPolicy;

  const AuthCode pending = CheckPending(kVerificationKindReset, normalized, code, now);
  if (pending != AuthCode::kOk) return pending;

  std::string passwd_hash;
  if (!HashPasswd(new_passwd, &passwd_hash)) return AuthCode::kStorageFailed;

  try {
    std::lock_guard<std::mutex> lock(db_->mutex());
    SQLite::Database& db = db_->db();
    SQLite::Transaction transaction(db, SQLite::TransactionBehavior::IMMEDIATE);

    {
      SQLite::Statement drop(
          db, "DELETE FROM account_verification WHERE kind = ? AND normalized = ?"
      );
      drop.bind(1, kVerificationKindReset);
      drop.bind(2, normalized);
      if (drop.exec() != 1) return AuthCode::kVerificationInvalid;
    }

    Uuid account_uuid;
    {
      SQLite::Statement query(
          db, "SELECT account_uuid FROM account_identity WHERE kind = ? AND normalized = ?"
      );
      query.bind(1, kIdentityKindEmail);
      query.bind(2, normalized);
      if (!query.executeStep()) return AuthCode::kVerificationInvalid;
      const std::optional<Uuid> stored = ColumnUuid(query.getColumn(0));
      if (!stored.has_value()) return AuthCode::kStorageFailed;
      account_uuid = *stored;
    }

    {
      SQLite::Statement update(
          db,
          "UPDATE account_credential SET password_hash = ?, updated_at = ? "
          "WHERE account_uuid = ?"
      );
      update.bind(1, passwd_hash);
      update.bind(2, now);
      BindUuid(&update, 3, account_uuid);
      if (update.exec() != 1) return AuthCode::kStorageFailed;
    }
    {
      SQLite::Statement drop(db, "DELETE FROM auth_token WHERE account_uuid = ?");
      BindUuid(&drop, 1, account_uuid);
      drop.exec();
    }

    transaction.commit();
    return AuthCode::kOk;
  } catch (const SQLite::Exception&) {
    return AuthCode::kStorageFailed;
  }
}

AuthCode AccountStore::ChangePasswd(
    const Uuid& account_uuid,
    std::string_view current_passwd,
    std::string_view new_passwd,
    int64_t now
) {
  if (current_passwd.empty()) return AuthCode::kBadRequest;
  if (!IsAcceptablePasswd(new_passwd)) return AuthCode::kPasswdPolicy;

  std::string passwd_hash;
  try {
    std::lock_guard<std::mutex> lock(db_->mutex());
    SQLite::Statement query(
        db_->db(), "SELECT password_hash FROM account_credential WHERE account_uuid = ?"
    );
    BindUuid(&query, 1, account_uuid);
    if (!query.executeStep()) return AuthCode::kStorageFailed;
    passwd_hash = query.getColumn(0).getString();
  } catch (const SQLite::Exception&) {
    return AuthCode::kStorageFailed;
  }

  if (crypto_pwhash_str_verify(
          passwd_hash.c_str(), current_passwd.data(), current_passwd.size()
      ) != 0) {
    return AuthCode::kBadCredentials;
  }

  std::string next_hash;
  if (!HashPasswd(new_passwd, &next_hash)) return AuthCode::kStorageFailed;

  try {
    std::lock_guard<std::mutex> lock(db_->mutex());
    SQLite::Database& db = db_->db();
    SQLite::Transaction transaction(db, SQLite::TransactionBehavior::IMMEDIATE);
    {
      // Conditional on the hash we verified: a concurrent reset that already
      // replaced it wins instead of being silently overwritten.
      SQLite::Statement update(
          db,
          "UPDATE account_credential SET password_hash = ?, updated_at = ? "
          "WHERE account_uuid = ? AND password_hash = ?"
      );
      update.bind(1, next_hash);
      update.bind(2, now);
      BindUuid(&update, 3, account_uuid);
      update.bind(4, passwd_hash);
      if (update.exec() != 1) return AuthCode::kBadCredentials;
    }
    {
      SQLite::Statement drop(db, "DELETE FROM auth_token WHERE account_uuid = ?");
      BindUuid(&drop, 1, account_uuid);
      drop.exec();
    }
    transaction.commit();
    return AuthCode::kOk;
  } catch (const SQLite::Exception&) {
    return AuthCode::kStorageFailed;
  }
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
          db,
          "SELECT t.account_uuid, t.expires_at, a.status, i.verified_at "
          "FROM auth_token t "
          "JOIN account a ON a.uuid = t.account_uuid "
          "JOIN account_identity i ON i.account_uuid = t.account_uuid AND i.kind = ? "
          "WHERE t.token_hash = ?"
      );
      query.bind(1, kIdentityKindEmail);
      query.bind(2, HashAuthToken(token));
      if (!query.executeStep()) return AuthCode::kAuthTokenRejected;
      const std::optional<Uuid> stored_uuid = ColumnUuid(query.getColumn(0));
      if (!stored_uuid.has_value()) return AuthCode::kStorageFailed;
      account_uuid = *stored_uuid;
      expires_at = query.getColumn(1).getInt64();

      const int status = query.getColumn(2).getInt();
      const int64_t verified_at = query.getColumn(3).getInt64();
      if (status != kAccountActive || verified_at <= 0) {
        // A disabled or unverified identity loses its token immediately.
        SQLite::Statement drop(db, "DELETE FROM auth_token WHERE token_hash = ?");
        drop.bind(1, HashAuthToken(token));
        drop.exec();
        transaction.commit();
        return status != kAccountActive ? AuthCode::kAccountDisabled
                                        : AuthCode::kIdentityNotVerified;
      }
    }

    if (expires_at <= now) {
      SQLite::Statement drop(db, "DELETE FROM auth_token WHERE token_hash = ?");
      drop.bind(1, HashAuthToken(token));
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
          "INSERT INTO auth_token(token_hash, account_uuid, issued_at, expires_at) "
          "VALUES (?, ?, ?, ?)"
      );
      insert.bind(1, HashAuthToken(next_token));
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
      SQLite::Statement query(
          db,
          "SELECT t.expires_at, a.status, i.verified_at "
          "FROM auth_token t "
          "JOIN account a ON a.uuid = t.account_uuid "
          "JOIN account_identity i ON i.account_uuid = t.account_uuid AND i.kind = ? "
          "WHERE t.token_hash = ?"
      );
      query.bind(1, kIdentityKindEmail);
      query.bind(2, HashAuthToken(token));
      if (!query.executeStep()) return AuthCode::kAuthTokenRejected;

      const int status = query.getColumn(1).getInt();
      const int64_t verified_at = query.getColumn(2).getInt64();
      if (status != kAccountActive || verified_at <= 0) {
        SQLite::Statement drop(db, "DELETE FROM auth_token WHERE token_hash = ?");
        drop.bind(1, HashAuthToken(token));
        drop.exec();
        return status != kAccountActive ? AuthCode::kAccountDisabled
                                        : AuthCode::kIdentityNotVerified;
      }

      const int64_t stored_expiry = query.getColumn(0).getInt64();
      if (stored_expiry <= now) {
        SQLite::Statement drop(db, "DELETE FROM auth_token WHERE token_hash = ?");
        drop.bind(1, HashAuthToken(token));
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
    SQLite::Statement drop(db_->db(), "DELETE FROM auth_token WHERE token_hash = ?");
    drop.bind(1, HashAuthToken(token));
    drop.exec();
    return AuthCode::kOk;
  } catch (const SQLite::Exception&) {
    return AuthCode::kStorageFailed;
  }
}

int AccountStore::RevokeAccount(
    const Uuid& account_uuid
) {
  try {
    std::lock_guard<std::mutex> lock(db_->mutex());
    SQLite::Statement drop(db_->db(), "DELETE FROM auth_token WHERE account_uuid = ?");
    BindUuid(&drop, 1, account_uuid);
    return drop.exec();
  } catch (const SQLite::Exception&) {
    return 0;
  }
}

int AccountStore::DeleteExpiredTokens(
    int64_t now
) {
  try {
    std::lock_guard<std::mutex> lock(db_->mutex());
    SQLite::Statement drop(db_->db(), "DELETE FROM auth_token WHERE expires_at <= ?");
    drop.bind(1, now);
    return drop.exec();
  } catch (const SQLite::Exception&) {
    return 0;
  }
}

void AccountStore::DeleteVerification(
    int kind,
    const std::string& normalized
) {
  try {
    std::lock_guard<std::mutex> lock(db_->mutex());
    SQLite::Statement drop(
        db_->db(), "DELETE FROM account_verification WHERE kind = ? AND normalized = ?"
    );
    drop.bind(1, kind);
    drop.bind(2, normalized);
    drop.exec();
  } catch (const SQLite::Exception&) {
  }
}

void AccountStore::RecordFailedAttempt(
    int kind,
    const std::string& normalized
) {
  try {
    std::lock_guard<std::mutex> lock(db_->mutex());
    SQLite::Database& db = db_->db();
    {
      SQLite::Statement bump(
          db,
          "UPDATE account_verification SET attempts = attempts + 1 "
          "WHERE kind = ? AND normalized = ?"
      );
      bump.bind(1, kind);
      bump.bind(2, normalized);
      bump.exec();
    }
    {
      SQLite::Statement prune(
          db,
          "DELETE FROM account_verification "
          "WHERE kind = ? AND normalized = ? AND attempts >= ?"
      );
      prune.bind(1, kind);
      prune.bind(2, normalized);
      prune.bind(3, kVerificationMaxAttempts);
      prune.exec();
    }
  } catch (const SQLite::Exception&) {
  }
}

}  // namespace mgkl
