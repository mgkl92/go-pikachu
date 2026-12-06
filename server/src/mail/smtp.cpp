#include "mail/smtp.h"

#include <sodium.h>

#include <cstdlib>
#include <cstring>
#include <ctime>
#include <string>
#include <vector>

#include "net/tcp.h"

namespace mgkl {
namespace {

constexpr int kSmtpTimeoutMs = 5000;
constexpr size_t kSmtpMaxReplyBytes = 8192;

std::string FormatDate() {
  const std::time_t now = std::time(nullptr);
  std::tm utc{};
#ifdef _WIN32
  gmtime_s(&utc, &now);
#else
  gmtime_r(&now, &utc);
#endif
  char text[64] = {};
  std::strftime(text, sizeof(text), "%a, %d %b %Y %H:%M:%S +0000", &utc);
  return text;
}

std::string Base64(
    const std::string& text
) {
  const size_t max_length =
      sodium_base64_ENCODED_LEN(text.size(), sodium_base64_VARIANT_ORIGINAL);
  std::vector<char> encoded(max_length);
  sodium_bin2base64(
      encoded.data(),
      encoded.size(),
      reinterpret_cast<const unsigned char*>(text.data()),
      text.size(),
      sodium_base64_VARIANT_ORIGINAL
  );
  return std::string(encoded.data());
}

std::string BuildMessage(
    const std::string& from,
    const std::string& to,
    const std::string& subject,
    const std::string& body
) {
  std::string message;
  message += "From: <" + from + ">\r\n";
  message += "To: <" + to + ">\r\n";
  message += "Subject: " + subject + "\r\n";
  message += "Date: " + FormatDate() + "\r\n";
  message += "MIME-Version: 1.0\r\n";
  message += "Content-Type: text/plain; charset=utf-8\r\n";
  message += "Content-Transfer-Encoding: 8bit\r\n";
  message += "\r\n";
  for (const char c : body) {
    if (c == '\n') {
      message += "\r\n";
    } else if (c != '\r') {
      message.push_back(c);
    }
  }
  message += "\r\n";
  return message;
}

std::string DotStuff(
    const std::string& message
) {
  std::string out;
  out.reserve(message.size() + 16);
  bool line_start = true;
  for (const char c : message) {
    if (line_start && c == '.') out.push_back('.');
    out.push_back(c);
    line_start = c == '\n';
  }
  if (!out.empty() && out.back() != '\n') out += "\r\n";
  return out;
}

// A small line-oriented SMTP client. Every exchange is bounded by the socket
// timeouts, so a silent relay cannot hold an auth thread forever.
class Connection {
 public:
  Connection() = default;
  ~Connection() {
    Close();
  }
  Connection(
      const Connection&
  ) = delete;
  Connection& operator=(
      const Connection&
  ) = delete;

  bool Open(
      const SmtpConfig& config,
      std::string* err
  ) {
    fd_ = tcp::Connect(config.host, config.port, err);
    if (fd_ == tcp::kInvalidSocket) return false;
    tcp::SetRecvTimeout(fd_, kSmtpTimeoutMs);
    tcp::SetSendTimeout(fd_, kSmtpTimeoutMs);

    int code = 0;
    if (!ReadReply(&code, err)) return false;
    if (code != 220) {
      *err = "smtp greeting: " + std::to_string(code);
      return false;
    }
    return true;
  }

  bool Command(
      const std::string& line,
      int* code,
      std::string* err
  ) {
    const std::string wire = line + "\r\n";
    if (!tcp::SendAll(
            fd_, reinterpret_cast<const uint8_t*>(wire.data()), wire.size()
        )) {
      *err = "smtp: send failed";
      return false;
    }
    return ReadReply(code, err);
  }

  bool WriteData(
      const std::string& data,
      std::string* err
  ) {
    if (!tcp::SendAll(fd_, reinterpret_cast<const uint8_t*>(data.data()), data.size())) {
      *err = "smtp: send failed";
      return false;
    }
    return true;
  }

  bool ReadReply(
      int* code,
      std::string* err
  ) {
    std::string line;
    if (!ReadLine(&line, err)) return false;
    if (line.size() < 3) {
      *err = "smtp: short reply";
      return false;
    }
    *code = std::atoi(line.substr(0, 3).c_str());
    while (line.size() > 3 && line[3] == '-') {
      if (!ReadLine(&line, err)) return false;
    }
    return true;
  }

  void Close() {
    if (fd_ != tcp::kInvalidSocket) {
      tcp::Close(fd_);
      fd_ = tcp::kInvalidSocket;
    }
  }

 private:
  bool ReadLine(
      std::string* line,
      std::string* err
  ) {
    for (;;) {
      const size_t end = buffer_.find("\r\n");
      if (end != std::string::npos) {
        *line = buffer_.substr(0, end);
        buffer_.erase(0, end + 2);
        return true;
      }
      if (buffer_.size() > kSmtpMaxReplyBytes) {
        *err = "smtp: reply too long";
        return false;
      }
      uint8_t chunk[1024];
      const int received = tcp::RecvRaw(fd_, chunk, sizeof(chunk));
      if (received <= 0) {
        *err = "smtp: connection closed";
        return false;
      }
      buffer_.append(reinterpret_cast<const char*>(chunk), static_cast<size_t>(received));
    }
  }

  tcp::Socket fd_ = tcp::kInvalidSocket;
  std::string buffer_;
};

bool Expect(
    Connection* connection,
    const std::string& line,
    int expected,
    std::string* err
) {
  int code = 0;
  if (!connection->Command(line, &code, err)) return false;
  if (code != expected) {
    *err = "smtp " + line.substr(0, line.find(' ')) + ": " + std::to_string(code);
    return false;
  }
  return true;
}

}  // namespace

bool SendSmtpMessage(
    const SmtpConfig& config,
    std::string_view to,
    std::string_view subject,
    std::string_view body,
    std::string* err
) {
  Connection connection;
  if (!connection.Open(config, err)) return false;

  if (!Expect(&connection, "EHLO pkq-ng", 250, err)) return false;

  if (!config.user.empty()) {
    const std::string plain = std::string(1, '\0') + config.user + '\0' + config.passwd;
    if (!Expect(&connection, "AUTH PLAIN " + Base64(plain), 235, err)) return false;
  }

  if (!Expect(&connection, "MAIL FROM:<" + config.from + ">", 250, err)) return false;
  if (!Expect(&connection, "RCPT TO:<" + std::string(to) + ">", 250, err)) return false;

  int code = 0;
  if (!connection.Command("DATA", &code, err)) return false;
  if (code != 354) {
    *err = "smtp DATA: " + std::to_string(code);
    return false;
  }

  const std::string message =
      BuildMessage(config.from, std::string(to), std::string(subject), std::string(body));
  if (!connection.WriteData(DotStuff(message) + ".\r\n", err)) return false;
  if (!connection.ReadReply(&code, err)) return false;
  if (code != 250) {
    *err = "smtp message: " + std::to_string(code);
    return false;
  }

  connection.Command("QUIT", &code, err);
  return true;
}

}  // namespace mgkl
