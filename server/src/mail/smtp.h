// One blocking SMTP submission. No queue and no retry: the caller reports the
// failure to the client instead of pretending the mail was sent.
#ifndef MGKL_PKQGO_MAIL_SMTP_H_
#define MGKL_PKQGO_MAIL_SMTP_H_

#include <cstdint>
#include <string>
#include <string_view>

namespace mgkl {

struct SmtpConfig {
  std::string host;
  uint16_t port = 587;
  std::string from;
  std::string user;
  std::string passwd;
};

bool SendSmtpMessage(
    const SmtpConfig& config,
    std::string_view to,
    std::string_view subject,
    std::string_view body,
    std::string* err
);

}  // namespace mgkl

#endif  // MGKL_PKQGO_MAIL_SMTP_H_
