#include "mail/mail.h"

#include <ctime>
#include <utility>

#include "mail/smtp.h"

namespace mgkl {
namespace {

std::string FormatUtc(
    int64_t timestamp
) {
  const std::time_t value = static_cast<std::time_t>(timestamp);
  std::tm utc{};
#ifdef _WIN32
  gmtime_s(&utc, &value);
#else
  gmtime_r(&value, &utc);
#endif
  char text[32] = {};
  std::strftime(text, sizeof(text), "%Y-%m-%d %H:%M:%S", &utc);
  return text;
}

}  // namespace

Mailer::Mailer(
    MailConfig config
) : config_(std::move(config)) {}

bool Mailer::enabled() const {
  return !config_.host.empty() && !config_.from.empty();
}

bool Mailer::SendVerificationCode(
    std::string_view to,
    std::string_view code,
    int64_t expires_at,
    std::string* err
) const {
  const std::string body = "Your verification code is " + std::string(code) +
                           ".\nIt expires at " + FormatUtc(expires_at) +
                           " UTC. If you did not ask to register, ignore this mail.\n";
  return Send(to, "Your verification code", body, err);
}

bool Mailer::SendAlreadyRegistered(
    std::string_view to,
    std::string* err
) const {
  const std::string body =
      "Somebody asked to register with this address, but the account already exists.\n"
      "Use the login or password reset flow instead. No code was issued.\n";
  return Send(to, "Your account already exists", body, err);
}

bool Mailer::SendPasswdResetCode(
    std::string_view to,
    std::string_view code,
    int64_t expires_at,
    std::string* err
) const {
  const std::string body = "Your password reset code is " + std::string(code) +
                           ".\nIt expires at " + FormatUtc(expires_at) +
                           " UTC. If you did not ask to reset it, ignore this mail.\n";
  return Send(to, "Your password reset code", body, err);
}

bool Mailer::Send(
    std::string_view to,
    std::string_view subject,
    std::string_view body,
    std::string* err
) const {
  if (!enabled()) {
    *err = "mail is not configured";
    return false;
  }
  const SmtpConfig smtp{config_.host, config_.port, config_.from, config_.user, config_.passwd};
  return SendSmtpMessage(smtp, to, subject, body, err);
}

}  // namespace mgkl
