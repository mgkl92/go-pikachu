// Outbound account mail.
//
// The mailer is deliberately synchronous: the caller sends before replying, so
// a relay failure becomes a visible error instead of a silently dropped code.
#ifndef MGKL_PKQGO_MAIL_MAIL_H_
#define MGKL_PKQGO_MAIL_MAIL_H_

#include <cstdint>
#include <string>
#include <string_view>

namespace mgkl {

struct MailConfig {
  std::string host;  // Empty: mail is not configured and registration is refused.
  uint16_t port = 587;
  std::string from;
  std::string user;  // Empty: no SMTP AUTH.
  std::string passwd;
};

class Mailer {
 public:
  explicit Mailer(
      MailConfig config
  );

  [[nodiscard]] bool enabled() const;

  bool SendVerificationCode(
      std::string_view to,
      std::string_view code,
      int64_t expires_at,
      std::string* err
  ) const;

  bool SendAlreadyRegistered(
      std::string_view to,
      std::string* err
  ) const;

  bool SendPasswdResetCode(
      std::string_view to,
      std::string_view code,
      int64_t expires_at,
      std::string* err
  ) const;

 private:
  bool Send(
      std::string_view to,
      std::string_view subject,
      std::string_view body,
      std::string* err
  ) const;

  MailConfig config_;
};

}  // namespace mgkl

#endif  // MGKL_PKQGO_MAIL_MAIL_H_
