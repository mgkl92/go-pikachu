#ifndef MGKL_PKQGO_ACCOUNT_ACCOUNT_H_
#define MGKL_PKQGO_ACCOUNT_ACCOUNT_H_

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

#include "store/database.h"
#include "store/uuid.h"

namespace mgkl {

enum class AuthCode : uint16_t {
  kOk = 0,                    // The operation succeeded.
  kBadRequest = 1,            // Missing or malformed identity, credential, code, or token.
  kBadCredentials = 2,        // Unknown identity or incorrect credential.
  kIdentityNotVerified = 3,   // Identity exists but has not been verified.
  kAlreadyAuthenticated = 4,  // Session is already authenticated; re-auth is rejected.
  kAuthTokenRejected = 5,     // Auth token is missing, expired, or revoked.
  kStorageFailed = 6,         // Database or internal storage failure.
  kRateLimited = 7,           // Too many attempts; retry later.
  kAccountDisabled = 8,       // Account is disabled by an operator.
  kVerificationInvalid = 9,   // Code is unknown, expired, already used, or out of attempts.
  kPasswdPolicy = 10,         // Passwd is shorter than 8 or longer than 128 bytes.
  kMailUnavailable = 11,      // The mail relay is not configured or refused the message.
};

// Which mail register.request must send. A registration request never reveals
// whether the identity exists: both cases answer with AuthCode::kOk.
enum class RegistrationStart : uint8_t {
  kCodeIssued = 0,         // A new code is stored; mail it to the identity.
  kAlreadyRegistered = 1,  // The identity exists; mail a notice and issue no code.
};

struct RegistrationTicket {
  std::string email;      // Normalized identity the mail must go to.
  std::string code;       // Empty when the identity already exists.
  int64_t expires_at = 0;  // 0 when the identity already exists.
};

struct AuthToken {
  std::string token;
  Uuid account_uuid{};
  int64_t expires_at = 0;
};

// Trims, lowercases, and rejects identities that cannot be mailed or used as a
// fixed-window rate-limit key. Shared by the store and the auth handlers.
std::string NormalizeIdentityEmail(
    std::string_view email
);

class AccountStore {
 public:
  explicit AccountStore(
      Database* db
  ) : db_(db) {}

  // Verifies identity and passwd. Slow by design (Argon2id) and called without
  // the session-issuing lock so two accounts never queue behind one hash.
  AuthCode Authenticate(
      std::string_view email,
      std::string_view passwd,
      int64_t now,
      Uuid* account_uuid,
      std::string* error_detail
  );

  // Replaces the account's token and records the login time. Fast; the caller
  // serializes it with session binding so the live socket and the token agree.
  AuthCode IssueToken(
      const Uuid& account_uuid,
      int64_t now,
      AuthToken* auth_token
  );

  // Stores (or refreshes) the pending verification row and returns what mail to
  // send. Applying the resend cooldown here keeps the throttling in one place.
  AuthCode BeginRegistration(
      std::string_view email,
      int64_t now,
      RegistrationTicket* ticket,
      RegistrationStart* start
  );

  // Removes the pending row after the mail relay refused it, so the user can
  // retry without waiting out the cooldown.
  void CancelRegistration(
      std::string_view email
  );

  // Consumes the code and creates account + identity + credential + auth token
  // in one transaction. Replaying a used or expired code is rejected.
  AuthCode CompleteRegistration(
      std::string_view email,
      std::string_view code,
      std::string_view passwd,
      int64_t now,
      AuthToken* auth_token
  );

  AuthCode Resume(
      std::string_view token,
      int64_t now,
      AuthToken* auth_token
  );

  // Verifies the current passwd and replaces it, revoking every token. The
  // caller closes the session; a fresh login is required.
  AuthCode ChangePasswd(
      const Uuid& account_uuid,
      std::string_view current_passwd,
      std::string_view new_passwd,
      int64_t now
  );

  // Password reset reuses the registration verification rows under a separate
  // kind. An unknown identity still answers kOk and mails nothing.
  AuthCode BeginPasswdReset(
      std::string_view email,
      int64_t now,
      RegistrationTicket* ticket,
      bool* send_code
  );
  void CancelPasswdReset(
      std::string_view email
  );
  AuthCode CompletePasswdReset(
      std::string_view email,
      std::string_view code,
      std::string_view new_passwd,
      int64_t now
  );

  AuthCode Heartbeat(
      std::string_view token,
      int64_t now,
      int64_t* expires_at
  );

  AuthCode Logout(
      std::string_view token
  );

  // Deletes every token for the account. Operator revoke; an online socket is
  // kicked with kAuthTokenRevoked at its next heartbeat.
  int RevokeAccount(
      const Uuid& account_uuid
  );

  // Deletes tokens past their absolute deadline. Run periodically.
  int DeleteExpiredTokens(
      int64_t now
  );

  // Lifetime of newly issued tokens. Resume never extends a deadline, so
  // lowering this only affects logins from that point on.
  void SetTokenLifetimeSeconds(
      int64_t seconds
  ) {
    token_lifetime_seconds_ = seconds;
  }

  static constexpr int64_t kAuthTokenLifetimeSeconds = 30 * 24 * 60 * 60;
  static constexpr int64_t kVerificationLifetimeSeconds = 30 * 60;
  static constexpr int64_t kVerificationCooldownSeconds = 60;
  static constexpr int kVerificationMaxAttempts = 5;
  static constexpr size_t kMinPasswdBytes = 8;
  static constexpr size_t kMaxPasswdBytes = 128;

 private:
  bool IdentityExists(
      const std::string& normalized
  );
  AuthCode StageVerification(
      int kind,
      const std::string& normalized,
      bool issue_code,
      int64_t now,
      RegistrationTicket* ticket
  );
  AuthCode CheckPending(
      int kind,
      const std::string& normalized,
      std::string_view code,
      int64_t now
  );
  void DeleteVerification(
      int kind,
      const std::string& normalized
  );
  void RecordFailedAttempt(
      int kind,
      const std::string& normalized
  );

  Database* db_;
  int64_t token_lifetime_seconds_ = kAuthTokenLifetimeSeconds;
};

}  // namespace mgkl

#endif  // MGKL_PKQGO_ACCOUNT_ACCOUNT_H_
