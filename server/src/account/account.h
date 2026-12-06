#ifndef MGKL_PKQGO_ACCOUNT_ACCOUNT_H_
#define MGKL_PKQGO_ACCOUNT_ACCOUNT_H_

#include <cstdint>
#include <string>
#include <string_view>

#include "store/database.h"
#include "store/uuid.h"

namespace mgkl {

enum class AuthCode : uint16_t {
  kOk = 0,                    // Login, resume, heartbeat, or logout succeeded.
  kBadRequest = 1,            // Missing or malformed identity, credential, or token.
  kBadCredentials = 2,        // Unknown identity or incorrect credential.
  kIdentityNotVerified = 3,   // Identity exists but has not been verified.
  kAlreadyAuthenticated = 4,  // Session is already authenticated; re-auth is rejected.
  kAuthTokenRejected = 5,     // Auth token is missing, expired, or revoked.
  kStorageFailed = 6,         // Database or internal storage failure.
  kRateLimited = 7,           // Too many attempts; retry later.
  kAccountDisabled = 8,       // Account is disabled by an operator.
};

struct AuthToken {
  std::string token;
  Uuid account_uuid{};
  int64_t expires_at = 0;
};

class AccountStore {
 public:
  explicit AccountStore(
      Database* db
  ) : db_(db) {}

  AuthCode Login(
      std::string_view email,
      std::string_view passwd,
      int64_t now,
      AuthToken* auth_token,
      std::string* error_detail
  );

  AuthCode Resume(
      std::string_view token,
      int64_t now,
      AuthToken* auth_token
  );

  AuthCode Heartbeat(
      std::string_view token,
      int64_t now,
      int64_t* expires_at
  );

  AuthCode Logout(
      std::string_view token
  );

  static constexpr int64_t kAuthTokenLifetimeSeconds = 30 * 24 * 60 * 60;

 private:
  Database* db_;
};

}  // namespace mgkl

#endif  // MGKL_PKQGO_ACCOUNT_ACCOUNT_H_
