// HTTP front end for the game port.
//
// The real client does not open the binary protocol first: the login exchange is
// plain HTTP on the *game* port, with the query appended directly after the slash
// (no '?' at all), and only later does it switch to framed packets on the same
// port. Contract measured from the shipped client (see CLIENT_HARNESS.md):
//
//   GET /&devid=<uni>&version=<ver>&qdevid=<qdevid>      -> login JSON
//   GET /select?accid=<accid>&serverID=<id>              -> reply ignored by client
//   GET /update_new?name=<pkg>&projectID=<id>            -> version check
//   GET /pm/chn/NewRes/minres.json                       -> resource manifest
//
// The login JSON keys are fixed: result / accid / uid / valid_time / server_list /
// login_history / age / login_ticket. `server_list` is a comma separated string of
// four fields per server: status(0 normal, 1 maintenance), display number, id, port.
#ifndef PKQ_HTTP_GATEWAY_HPP_
#define PKQ_HTTP_GATEWAY_HPP_

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace pkq {

struct HttpRequest {
  std::string method;
  std::string target;
  std::string path;
  std::vector<std::pair<std::string, std::string>> query;
  std::vector<std::pair<std::string, std::string>> headers;
  std::string body;

  [[nodiscard]] const std::string* Query(std::string_view name) const;
  [[nodiscard]] const std::string* Header(std::string_view name) const;
};

struct HttpResponse {
  int status = 200;
  std::string content_type = "application/json; charset=utf-8";
  std::string body;
};

// True when the first bytes look like the start of an HTTP request. Used to tell
// an HTTP connection apart from one that already carries framed game packets.
bool LooksLikeHttp(std::span<const uint8_t> head);

// Parses one request from `raw`. Returns false when the buffer does not yet hold a
// complete request (headers plus Content-Length body). `*consumed` is set on
// success so callers can pipeline.
bool ParseHttpRequest(std::string_view raw, HttpRequest* out, size_t* consumed);

std::string EncodeHttpResponse(const HttpResponse& response);

// `server_list` record understood by the client. The parser walks
// status -> display -> id -> port -> ip and requires a comma after each, so the IP
// must be present as the trailing string field.
std::string BuildServerListField(uint16_t game_port, std::string_view advertise_ip);

// Reply for `/update_new`. `type` is mandatory: the client evaluates
// atoi(value["type"].asCString()) with no null check, so omitting it crashes it.
std::string BuildVersionReply();

// The measured login reply. `ticket` is the account token, `valid_time` is an
// absolute unix timestamp.
std::string BuildLoginReply(std::string_view accid, std::string_view ticket,
                            uint16_t game_port, std::string_view advertise_ip,
                            int64_t valid_time);

}  // namespace pkq

#endif  // PKQ_HTTP_GATEWAY_HPP_
