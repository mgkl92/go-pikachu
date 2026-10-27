#include "pkq/http_gateway.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>

namespace pkq {
namespace {

// `TK_LayerFirstLogin::onVersionHttpMsgRecv` does
//   atoi(value["type"].asCString())
// with no null check, so a reply without `type` crashes the client. The dialog
// fields are consumed by the same handler when type != 0.
constexpr std::string_view kVersionReply =
    "{\"result\":0,\"type\":\"0\",\"title\":\"\",\"url\":\"\","
    "\"content\":\"\",\"button1\":\"\",\"button2\":\"\"}";

std::string_view Trim(std::string_view text) {
  while (!text.empty() && (text.front() == ' ' || text.front() == '\t')) text.remove_prefix(1);
  while (!text.empty() && (text.back() == ' ' || text.back() == '\t' || text.back() == '\r')) {
    text.remove_suffix(1);
  }
  return text;
}

bool EqualsIgnoreCase(std::string_view lhs, std::string_view rhs) {
  if (lhs.size() != rhs.size()) return false;
  for (size_t i = 0; i < lhs.size(); ++i) {
    if (std::tolower(static_cast<unsigned char>(lhs[i])) !=
        std::tolower(static_cast<unsigned char>(rhs[i]))) {
      return false;
    }
  }
  return true;
}

// Decodes %XX sequences; malformed escapes are kept verbatim.
std::string PercentDecode(std::string_view text) {
  std::string out;
  out.reserve(text.size());
  for (size_t i = 0; i < text.size(); ++i) {
    if (text[i] == '%' && i + 2 < text.size()) {
      const auto hex = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
      };
      const int high = hex(text[i + 1]);
      const int low = hex(text[i + 2]);
      if (high >= 0 && low >= 0) {
        out.push_back(static_cast<char>(high * 16 + low));
        i += 2;
        continue;
      }
    }
    if (text[i] == '+') {
      out.push_back(' ');
      continue;
    }
    out.push_back(text[i]);
  }
  return out;
}

void ParseQueryInto(std::string_view text, std::vector<std::pair<std::string, std::string>>* out) {
  size_t start = 0;
  while (start <= text.size()) {
    const size_t amp = text.find('&', start);
    const std::string_view pair =
        amp == std::string_view::npos ? text.substr(start) : text.substr(start, amp - start);
    if (!pair.empty()) {
      const size_t equal = pair.find('=');
      const std::string_view name = equal == std::string_view::npos ? pair : pair.substr(0, equal);
      const std::string_view value =
          equal == std::string_view::npos ? std::string_view{} : pair.substr(equal + 1);
      out->emplace_back(PercentDecode(name), PercentDecode(value));
    }
    if (amp == std::string_view::npos) break;
    start = amp + 1;
  }
}

std::string FormatInt(long long value) { return std::to_string(value); }

}  // namespace

const std::string* HttpRequest::Query(std::string_view name) const {
  for (const auto& [key, value] : query) {
    if (key == name) return &value;
  }
  return nullptr;
}

const std::string* HttpRequest::Header(std::string_view name) const {
  for (const auto& [key, value] : headers) {
    if (EqualsIgnoreCase(key, name)) return &value;
  }
  return nullptr;
}

std::string BuildVersionReply() { return std::string(kVersionReply); }

bool LooksLikeHttp(std::span<const uint8_t> head) {
  static constexpr std::string_view kMethods[] = {"GET ", "POST", "HEAD", "PUT ", "OPTIONS"};
  if (head.size() < 4) return false;
  const std::string_view text(reinterpret_cast<const char*>(head.data()), head.size());
  for (const std::string_view method : kMethods) {
    if (text.size() >= method.size() && text.substr(0, method.size()) == method) return true;
  }
  return false;
}

bool ParseHttpRequest(std::string_view raw, HttpRequest* out, size_t* consumed) {
  const size_t head_end = raw.find("\r\n\r\n");
  if (head_end == std::string_view::npos) return false;
  const std::string_view head = raw.substr(0, head_end);

  const size_t first_eol = head.find("\r\n");
  const std::string_view request_line =
      first_eol == std::string_view::npos ? head : head.substr(0, first_eol);
  const size_t first_space = request_line.find(' ');
  if (first_space == std::string_view::npos) return false;
  const size_t second_space = request_line.find(' ', first_space + 1);
  out->method = std::string(Trim(request_line.substr(0, first_space)));
  out->target = std::string(Trim(second_space == std::string_view::npos
                                     ? request_line.substr(first_space + 1)
                                     : request_line.substr(first_space + 1,
                                                           second_space - first_space - 1)));

  out->headers.clear();
  if (first_eol != std::string_view::npos) {
    size_t pos = first_eol + 2;
    while (pos < head.size()) {
      const size_t eol = head.find("\r\n", pos);
      const std::string_view line =
          eol == std::string_view::npos ? head.substr(pos) : head.substr(pos, eol - pos);
      const size_t colon = line.find(':');
      if (colon != std::string_view::npos) {
        out->headers.emplace_back(std::string(Trim(line.substr(0, colon))),
                                  std::string(Trim(line.substr(colon + 1))));
      }
      if (eol == std::string_view::npos) break;
      pos = eol + 2;
    }
  }

  size_t content_length = 0;
  for (const auto& [key, value] : out->headers) {
    if (EqualsIgnoreCase(key, "content-length")) {
      content_length = static_cast<size_t>(std::strtoul(value.c_str(), nullptr, 10));
    }
  }
  const size_t body_start = head_end + 4;
  if (raw.size() < body_start + content_length) return false;
  out->body.assign(raw.substr(body_start, content_length));

  // The client appends its parameters straight onto the base URL, so targets such
  // as "/&devid=x&version=y" arrive without a '?' separator.
  std::string_view rest = out->target;
  const size_t question = rest.find('?');
  std::string_view path_part = rest;
  std::string_view query_part;
  if (question != std::string_view::npos) {
    path_part = rest.substr(0, question);
    query_part = rest.substr(question + 1);
  }
  out->query.clear();
  if (query_part.empty()) {
    const size_t amp = path_part.find('&');
    if (amp != std::string_view::npos) {
      query_part = path_part.substr(amp + 1);
      path_part = path_part.substr(0, amp);
    }
  }
  out->path = std::string(path_part.empty() ? "/" : path_part);
  ParseQueryInto(query_part, &out->query);

  *consumed = body_start + content_length;
  return true;
}

std::string EncodeHttpResponse(const HttpResponse& response) {
  std::string out;
  out.reserve(response.body.size() + 160);
  out += "HTTP/1.1 ";
  out += std::to_string(response.status);
  out += (response.status == 200) ? " OK" : " Not Found";
  out += "\r\nContent-Type: ";
  out += response.content_type;
  out += "\r\nContent-Length: ";
  out += std::to_string(response.body.size());
  // The client's HTTP layer finishes on Content-Length, so keep the socket open
  // until it has read the body.
  out += "\r\nConnection: keep-alive\r\n\r\n";
  out += response.body;
  return out;
}

std::string BuildServerListField(uint16_t game_port, std::string_view advertise_ip) {
  // status: 0 = full ("爆满"), 1 = maintenance ("维护"), 2 = open.
  std::string out = "2,1,1,";
  out += std::to_string(game_port);
  out += ',';
  out += advertise_ip;
  return out;
}

std::string BuildLoginReply(std::string_view accid, std::string_view ticket,
                            uint16_t game_port, std::string_view advertise_ip,
                            int64_t valid_time) {
  std::string out;
  out.reserve(256);
  out += "{\"result\":0,\"accid\":\"";
  out += accid;
  out += "\",\"uid\":\"";
  out += accid;
  out += "\",\"valid_time\":";
  out += FormatInt(valid_time);
  out += ",\"server_list\":\"";
  out += BuildServerListField(game_port, advertise_ip);
  // SDKManager.toGetLoginRepost (classes2.dex, SDKManager.java:408) reads
  // JSONObject.getString("accounttype") with no optString fallback: a reply
  // without it throws JSONException and the channel login repost flow dies,
  // leaving the title/server-list flow stuck. "0" is the normal-account type.
  out += "\",\"accounttype\":\"0\",\"login_history\":\"\",\"age\":0,\"login_ticket\":\"";
  out += ticket;
  out += "\"}";
  return out;
}

}  // namespace pkq
