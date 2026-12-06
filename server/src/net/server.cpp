#include "net/server.h"

#include <spdlog/spdlog.h>

#include <cerrno>
#include <cstring>
#include <ctime>
#include <optional>
#include <span>
#include <thread>
#include <utility>
#include <vector>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
#endif

#include "role/zone_config.h"
#include "wire/codec.h"
#include "wire/ws.h"

namespace mgkl {
namespace {

#ifdef _WIN32
using socket_t = SOCKET;
constexpr socket_t kInvalidSocket = INVALID_SOCKET;

void CloseSocket(
    socket_t fd
) {
  closesocket(fd);
}
void ShutdownSocket(
    socket_t fd
) {
  ::shutdown(fd, SD_BOTH);
}

int SendRaw(
    socket_t fd,
    const uint8_t* data,
    size_t size
) {
  return ::send(fd, reinterpret_cast<const char*>(data), static_cast<int>(size), 0);
}

int RecvRaw(
    socket_t fd,
    uint8_t* data,
    size_t size
) {
  return ::recv(fd, reinterpret_cast<char*>(data), static_cast<int>(size), 0);
}

bool IsRecvTimeout() {
  const int error = WSAGetLastError();
  return error == WSAETIMEDOUT || error == WSAEWOULDBLOCK;
}
#else
using socket_t = int;
constexpr socket_t kInvalidSocket = -1;

void CloseSocket(
    socket_t fd
) {
  close(fd);
}
void ShutdownSocket(
    socket_t fd
) {
  ::shutdown(fd, SHUT_RDWR);
}

int SendRaw(
    socket_t fd,
    const uint8_t* data,
    size_t size
) {
  return static_cast<int>(::send(fd, data, size, 0));
}

int RecvRaw(
    socket_t fd,
    uint8_t* data,
    size_t size
) {
  return static_cast<int>(::recv(fd, data, size, 0));
}

bool IsRecvTimeout() {
  return errno == EAGAIN || errno == EWOULDBLOCK;
}
#endif

bool SetRecvTimeout(
    socket_t fd,
    int milliseconds
) {
#ifdef _WIN32
  const DWORD timeout = static_cast<DWORD>(milliseconds);
  return ::setsockopt(
             fd, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&timeout), sizeof(timeout)
         ) == 0;
#else
  timeval timeout{};
  timeout.tv_sec = milliseconds / 1000;
  timeout.tv_usec = (milliseconds % 1000) * 1000;
  return ::setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout)) == 0;
#endif
}

bool SendAll(
    socket_t fd,
    const uint8_t* data,
    size_t size
) {
  size_t sent = 0;
  while (sent < size) {
    const int written = SendRaw(fd, data + sent, size - sent);
    if (written <= 0) return false;
    sent += static_cast<size_t>(written);
  }
  return true;
}

constexpr int kRecvTimeoutMs = 1000;
constexpr int kPreAuthTimeoutSeconds = 10;
constexpr int kIdleTimeoutSeconds = 60;

void WriteCode(
    Writer* out,
    uint16_t code,
    bool ok
) {
  out->U16(code);
  out->U8(ok ? 1 : 0);
}

void WriteAuthCode(
    Writer* out,
    AuthCode code
) {
  WriteCode(out, static_cast<uint16_t>(code), code == AuthCode::kOk);
}

}  // namespace

struct Server::Conn {
  socket_t fd = kInvalidSocket;
  std::string peer;
  bool ws = false;
  bool upgraded = false;
  std::vector<uint8_t> buffer;
  std::vector<uint8_t> ws_message;
  std::shared_ptr<Session> session;
};

Server::Server(
    AccountStore* accounts,
    RoleStore* roles,
    const ZoneConfig* zones
) : accounts_(accounts), roles_(roles), zones_(zones) {}

Server::~Server() {
  Stop();
}

bool Server::Start(
    uint16_t port,
    std::string* err
) {
  const socket_t fd = ::socket(AF_INET, SOCK_STREAM, 0);
  if (fd == kInvalidSocket) {
    *err = "socket() failed";
    return false;
  }
  int reuse = 1;
  ::setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&reuse), sizeof(reuse));

  sockaddr_in address{};
  address.sin_family = AF_INET;
  address.sin_addr.s_addr = htonl(INADDR_ANY);
  address.sin_port = htons(port);
  if (::bind(fd, reinterpret_cast<sockaddr*>(&address), sizeof(address)) != 0) {
    *err = "bind() failed: port " + std::to_string(port) + " is taken";
    CloseSocket(fd);
    return false;
  }
  if (::listen(fd, 64) != 0) {
    *err = "listen() failed";
    CloseSocket(fd);
    return false;
  }
  listen_fd_ = static_cast<intptr_t>(fd);
  port_ = port;
  return true;
}

void Server::Run() {
  while (!stopping_.load()) {
    sockaddr_in peer{};
#ifdef _WIN32
    int peer_length = sizeof(peer);
#else
    socklen_t peer_length = sizeof(peer);
#endif
    const socket_t fd = ::accept(
        static_cast<socket_t>(listen_fd_), reinterpret_cast<sockaddr*>(&peer), &peer_length
    );
    if (fd == kInvalidSocket) {
      if (stopping_.load()) break;
      continue;
    }

    char text[INET_ADDRSTRLEN] = {};
    inet_ntop(AF_INET, &peer.sin_addr, text, sizeof(text));
    auto* conn = new Conn();
    conn->fd = fd;
    conn->peer = std::string(text) + ":" + std::to_string(ntohs(peer.sin_port));
    SetRecvTimeout(fd, kRecvTimeoutMs);
    conn->session = std::make_shared<Session>();
    conn->session->id = next_session_id_.fetch_add(1);
    conn->session->peer = conn->peer;
    conn->session->fd = static_cast<intptr_t>(fd);
    conn->session->last_activity = static_cast<int64_t>(std::time(nullptr));

    spdlog::info("[net] open  {} session={}", conn->peer, conn->session->id);
    std::thread([this, conn]() { Serve(conn); }).detach();
  }
}

void Server::Stop() {
  stopping_.store(true);
  if (listen_fd_ != -1) {
    CloseSocket(static_cast<socket_t>(listen_fd_));
    listen_fd_ = -1;
  }
}

void Server::Serve(
    Conn* conn
) {
  uint8_t chunk[8192];
  for (;;) {
    if (conn->session->displaced.load()) break;
    const int received = RecvRaw(conn->fd, chunk, sizeof(chunk));
    if (received <= 0) {
      if (received < 0 && IsRecvTimeout()) {
        const int64_t now = static_cast<int64_t>(std::time(nullptr));
        const int timeout = conn->session->state == SessionState::kAnonymous
                                ? kPreAuthTimeoutSeconds
                                : kIdleTimeoutSeconds;
        if (now - conn->session->last_activity >= timeout) break;
        continue;
      }
      break;
    }
    conn->session->last_activity = static_cast<int64_t>(std::time(nullptr));
    conn->buffer.insert(conn->buffer.end(), chunk, chunk + received);

    if (!conn->upgraded) {
      if (!conn->ws && LooksLikeHttpRequest(conn->buffer)) conn->ws = true;
      if (conn->ws) {
        size_t header_bytes = 0;
        std::string response;
        if (!BuildUpgradeResponse(conn->buffer, &header_bytes, &response)) {
          if (conn->buffer.size() > 16384) break;
          continue;
        }
        if (!SendAll(
                conn->fd, reinterpret_cast<const uint8_t*>(response.data()), response.size()
            )) {
          break;
        }
        conn->buffer.erase(conn->buffer.begin(), conn->buffer.begin() + header_bytes);
        conn->session->websocket.store(true);
        spdlog::info("[net] upgrade {} -> websocket", conn->peer);
      }
      conn->upgraded = true;
    }

    const bool alive = conn->ws ? PumpWebSocket(conn) : DrainFrames(conn, &conn->buffer);
    if (!alive) break;
  }

  registry_.Remove(conn->session);
  spdlog::info("[net] close {} session={}", conn->peer, conn->session->id);
  {
    std::lock_guard<std::mutex> lock(conn->session->socket_mutex);
    if (conn->session->fd >= 0) {
      CloseSocket(static_cast<socket_t>(conn->session->fd));
      conn->session->fd = -1;
    }
  }
  delete conn;
}

bool Server::PumpWebSocket(
    Conn* conn
) {
  size_t offset = 0;
  for (;;) {
    WsFrame ws_frame;
    size_t used = 0;
    const WsReadStatus status =
        ReadWsFrame(std::span<const uint8_t>(conn->buffer).subspan(offset), &ws_frame, &used);
    if (status == WsReadStatus::kNeedMore) break;
    if (status == WsReadStatus::kBad) return false;
    offset += used;

    if (ws_frame.opcode == kWsOpClose) return false;
    if (ws_frame.opcode == kWsOpPing) {
      const std::vector<uint8_t> pong = EncodeWsFrame(kWsOpPong, ws_frame.payload);
      if (!SendAll(conn->fd, pong.data(), pong.size())) return false;
      continue;
    }
    if (ws_frame.opcode == kWsOpPong) continue;

    std::vector<uint8_t> message;
    if (ws_frame.opcode == kWsOpBinary || ws_frame.opcode == kWsOpText) {
      if (!ws_frame.fin) {
        conn->ws_message = std::move(ws_frame.payload);
        continue;
      }
      message = std::move(ws_frame.payload);
    } else if (ws_frame.opcode == kWsOpContinuation) {
      conn->ws_message.insert(
          conn->ws_message.end(), ws_frame.payload.begin(), ws_frame.payload.end()
      );
      if (!ws_frame.fin) continue;
      message = std::move(conn->ws_message);
      conn->ws_message.clear();
    } else {
      return false;
    }

    if (!DrainFrames(conn, &message)) return false;
  }
  conn->buffer.erase(conn->buffer.begin(), conn->buffer.begin() + offset);
  return true;
}

bool Server::DrainFrames(
    Conn* conn,
    std::vector<uint8_t>* data
) {
  size_t offset = 0;
  for (;;) {
    if (conn->session->displaced.load()) return false;

    Frame frame;
    size_t consumed = 0;
    const DecodeStatus status =
        DecodeClientFrame(std::span<const uint8_t>(*data).subspan(offset), &frame, &consumed);
    if (status == DecodeStatus::kNeedMore) break;
    if (status == DecodeStatus::kBad) return false;
    offset += consumed;

    Writer payload;
    bool close_after_reply = false;
    const DispatchResult result = Dispatch(conn->session, frame, &payload, &close_after_reply);
    if (result == DispatchResult::kClose) return false;
    if (result == DispatchResult::kUnknown) {
      spdlog::warn("[cmd] 0x{:04X} from {} has no handler", frame.cmd, conn->peer);
      continue;
    }

    if (!SendFrame(*conn->session, static_cast<uint16_t>(frame.cmd + 1), payload)) return false;
    if (close_after_reply) return false;
  }
  data->erase(data->begin(), data->begin() + offset);
  return true;
}

Server::DispatchResult Server::Dispatch(
    const std::shared_ptr<Session>& session,
    const Frame& frame,
    Writer* out,
    bool* close_after_reply
) {
  if (session->state == SessionState::kClosing) return DispatchResult::kClose;

  const int64_t now = static_cast<int64_t>(std::time(nullptr));
  if (session->state != SessionState::kAnonymous && session->expires_at > 0 &&
      now >= session->expires_at) {
    Displace(session, KickReason::kAuthTokenExpired);
    return DispatchResult::kClose;
  }

  Reader in(frame.payload);
  switch (frame.cmd) {
    case kCmdAuthLogin:
      OnAuthLogin(session, &in, out);
      break;
    case kCmdAuthResume:
      OnAuthResume(session, &in, out);
      break;
    case kCmdAuthHeartbeat:
      OnAuthHeartbeat(session, &in, out, close_after_reply);
      break;
    case kCmdAuthLogout:
      OnAuthLogout(session, &in, out, close_after_reply);
      break;
    case kCmdZoneList:
      OnZoneList(session, &in, out);
      break;
    case kCmdZoneSelect:
      OnZoneSelect(session, &in, out);
      break;
    case kCmdZoneExit:
      OnZoneExit(session, &in, out);
      break;
    case kCmdRoleInfo:
      OnRoleInfo(session, &in, out);
      break;
    case kCmdRoleCreate:
      OnRoleCreate(session, &in, out);
      break;
    default:
      return DispatchResult::kUnknown;
  }
  return DispatchResult::kHandled;
}

void Server::BindSession(
    const std::shared_ptr<Session>& session,
    const Uuid& account_uuid,
    KickReason reason
) {
  std::shared_ptr<Session> old_session = registry_.Bind(account_uuid, session);
  if (old_session != nullptr) Displace(old_session, reason);
}

void Server::Displace(
    const std::shared_ptr<Session>& old_session,
    KickReason reason
) {
  if (old_session == nullptr) return;
  old_session->displaced.store(true);
  SendKickAndShutdown(old_session, reason);
}

bool Server::SendFrame(
    const Session& session,
    uint16_t cmd,
    const Writer& payload
) {
  std::lock_guard<std::mutex> lock(session.socket_mutex);
  if (session.fd < 0) return false;
  std::vector<uint8_t> wire = EncodeServerFrame(cmd, payload.bytes());
  if (session.websocket.load()) wire = EncodeWsFrame(kWsOpBinary, wire);
  return SendAll(static_cast<socket_t>(session.fd), wire.data(), wire.size());
}

bool Server::SendKickAndShutdown(
    const std::shared_ptr<Session>& session,
    KickReason reason
) {
  std::lock_guard<std::mutex> lock(session->socket_mutex);
  if (session->fd < 0) return false;

  Writer payload;
  payload.U16(static_cast<uint16_t>(reason));
  std::vector<uint8_t> wire = EncodeServerFrame(kCmdAuthKick, payload.bytes());
  if (session->websocket.load()) wire = EncodeWsFrame(kWsOpBinary, wire);
  const bool sent = SendAll(static_cast<socket_t>(session->fd), wire.data(), wire.size());
  ShutdownSocket(static_cast<socket_t>(session->fd));
  return sent;
}

void Server::OnAuthLogin(
    const std::shared_ptr<Session>& session,
    Reader* in,
    Writer* out
) {
  if (session->state != SessionState::kAnonymous) {
    WriteAuthCode(out, AuthCode::kAlreadyAuthenticated);
    return;
  }

  std::string email;
  std::string passwd;
  if (!in->Str(&email) || !in->Str(&passwd)) {
    WriteAuthCode(out, AuthCode::kBadRequest);
    return;
  }

  const int64_t now = static_cast<int64_t>(std::time(nullptr));
  AuthToken auth_token;
  std::string error_detail;
  std::lock_guard<std::mutex> auth_lock(auth_mutex_);
  const AuthCode code = accounts_->Login(email, passwd, now, &auth_token, &error_detail);
  WriteAuthCode(out, code);
  if (code != AuthCode::kOk) {
    spdlog::warn("[auth] login refused ({})", error_detail);
    return;
  }

  session->account_uuid = auth_token.account_uuid;
  session->token = auth_token.token;
  session->expires_at = auth_token.expires_at;
  session->state = SessionState::kAuthenticated;
  BindSession(session, auth_token.account_uuid, KickReason::kAnotherLogin);

  out->Str(auth_token.token);
  out->U64(static_cast<uint64_t>(auth_token.expires_at));
  out->U64(static_cast<uint64_t>(now));
  spdlog::info("[auth] login {}", auth_token.account_uuid.ToHex());
}

void Server::OnAuthResume(
    const std::shared_ptr<Session>& session,
    Reader* in,
    Writer* out
) {
  if (session->state != SessionState::kAnonymous) {
    WriteAuthCode(out, AuthCode::kAlreadyAuthenticated);
    return;
  }

  std::string token;
  if (!in->Str(&token) || token.empty()) {
    WriteAuthCode(out, AuthCode::kBadRequest);
    return;
  }

  const int64_t now = static_cast<int64_t>(std::time(nullptr));
  AuthToken auth_token;
  std::lock_guard<std::mutex> auth_lock(auth_mutex_);
  const AuthCode code = accounts_->Resume(token, now, &auth_token);
  WriteAuthCode(out, code);
  if (code != AuthCode::kOk) return;

  session->account_uuid = auth_token.account_uuid;
  session->token = auth_token.token;
  session->expires_at = auth_token.expires_at;
  session->state = SessionState::kAuthenticated;
  BindSession(session, auth_token.account_uuid, KickReason::kAnotherResume);

  out->Str(auth_token.token);
  out->U64(static_cast<uint64_t>(auth_token.expires_at));
  spdlog::info("[auth] resume {}", auth_token.account_uuid.ToHex());
}

void Server::OnAuthHeartbeat(
    const std::shared_ptr<Session>& session,
    Reader* in,
    Writer* out,
    bool* close_after_reply
) {
  (void)in;
  if (session->state == SessionState::kAnonymous) {
    WriteAuthCode(out, AuthCode::kAuthTokenRejected);
    *close_after_reply = true;
    return;
  }

  const int64_t now = static_cast<int64_t>(std::time(nullptr));
  int64_t expires_at = 0;
  const AuthCode code = accounts_->Heartbeat(session->token, now, &expires_at);
  WriteAuthCode(out, code);
  if (code != AuthCode::kOk) {
    *close_after_reply = true;
    return;
  }

  session->expires_at = expires_at;
  out->U64(static_cast<uint64_t>(now));
  out->U64(static_cast<uint64_t>(expires_at));
}

void Server::OnAuthLogout(
    const std::shared_ptr<Session>& session,
    Reader* in,
    Writer* out,
    bool* close_after_reply
) {
  (void)in;
  if (session->state == SessionState::kAnonymous) {
    WriteAuthCode(out, AuthCode::kAuthTokenRejected);
    *close_after_reply = true;
    return;
  }

  const AuthCode code = accounts_->Logout(session->token);
  WriteAuthCode(out, code);
  if (code != AuthCode::kOk) return;

  registry_.Remove(session);
  session->state = SessionState::kClosing;
  session->token.clear();
  *close_after_reply = true;
}

void Server::OnZoneList(
    const std::shared_ptr<Session>& session,
    Reader* in,
    Writer* out
) {
  (void)in;
  if (session->state == SessionState::kAnonymous) {
    WriteCode(out, static_cast<uint16_t>(ZoneCode::kNotAuthenticated), false);
    return;
  }

  std::vector<std::optional<Role>> role_list;
  role_list.reserve(zones_->zones().size());
  for (const Zone& zone : zones_->zones()) {
    role_list.push_back(roles_->LoadByAccountZone(session->account_uuid, zone.id));
  }

  WriteCode(out, static_cast<uint16_t>(ZoneCode::kOk), true);
  out->U16(static_cast<uint16_t>(zones_->zones().size()));
  for (size_t i = 0; i < zones_->zones().size(); ++i) {
    const Zone& zone = zones_->zones()[i];
    out->U32(zone.id);
    out->Str(zone.name);
    out->U8(zone.active ? 1 : 0);
    out->U8(role_list[i].has_value() ? 1 : 0);
    if (role_list[i].has_value()) WriteRoleSummary(*role_list[i], out);
  }
}

void Server::OnZoneSelect(
    const std::shared_ptr<Session>& session,
    Reader* in,
    Writer* out
) {
  if (session->state == SessionState::kAnonymous) {
    WriteCode(out, static_cast<uint16_t>(ZoneCode::kNotAuthenticated), false);
    return;
  }

  uint32_t zone_id = 0;
  if (!in->U32(&zone_id)) {
    WriteCode(out, static_cast<uint16_t>(ZoneCode::kBadRequest), false);
    return;
  }
  const Zone* zone = zones_->Find(zone_id);
  if (zone == nullptr) {
    WriteCode(out, static_cast<uint16_t>(ZoneCode::kNotFound), false);
    return;
  }
  if (!zone->active) {
    WriteCode(out, static_cast<uint16_t>(ZoneCode::kInactive), false);
    return;
  }

  const std::optional<Role> role = roles_->LoadByAccountZone(session->account_uuid, zone_id);
  session->zone_id = zone_id;
  if (role.has_value()) {
    session->role_uuid = role->uuid;
    session->state = SessionState::kInGame;
  } else {
    session->role_uuid = Uuid{};
    session->state = SessionState::kNaming;
  }

  WriteCode(out, static_cast<uint16_t>(ZoneCode::kOk), true);
  out->U8(role.has_value() ? 1 : 2);
  if (role.has_value()) WriteRoleSummary(*role, out);
}

void Server::OnZoneExit(
    const std::shared_ptr<Session>& session,
    Reader* in,
    Writer* out
) {
  (void)in;
  if (session->state == SessionState::kAnonymous) {
    WriteCode(out, static_cast<uint16_t>(ZoneCode::kNotAuthenticated), false);
    return;
  }
  if (session->state == SessionState::kAuthenticated) {
    WriteCode(out, static_cast<uint16_t>(ZoneCode::kNoZone), false);
    return;
  }

  session->zone_id = 0;
  session->role_uuid = Uuid{};
  session->state = SessionState::kAuthenticated;
  WriteCode(out, static_cast<uint16_t>(ZoneCode::kOk), true);
}

void Server::OnRoleInfo(
    const std::shared_ptr<Session>& session,
    Reader* in,
    Writer* out
) {
  (void)in;
  if (session->state == SessionState::kAnonymous) {
    WriteCode(out, static_cast<uint16_t>(RoleCode::kNotAuthenticated), false);
    return;
  }
  if (session->state == SessionState::kAuthenticated) {
    WriteCode(out, static_cast<uint16_t>(RoleCode::kNoRole), false);
    return;
  }
  if (session->state != SessionState::kInGame) {
    WriteCode(out, static_cast<uint16_t>(RoleCode::kNoRole), false);
    return;
  }

  const std::optional<Role> role = roles_->LoadByUuid(session->role_uuid);
  if (!role.has_value()) {
    WriteCode(out, static_cast<uint16_t>(RoleCode::kNoRole), false);
    return;
  }

  WriteCode(out, static_cast<uint16_t>(RoleCode::kOk), true);
  WriteRoleInfo(*role, out);
}

void Server::OnRoleCreate(
    const std::shared_ptr<Session>& session,
    Reader* in,
    Writer* out
) {
  if (session->state == SessionState::kAnonymous) {
    WriteCode(out, static_cast<uint16_t>(RoleCode::kNotAuthenticated), false);
    return;
  }
  if (session->state == SessionState::kAuthenticated) {
    WriteCode(out, static_cast<uint16_t>(RoleCode::kNoRole), false);
    return;
  }
  if (session->state == SessionState::kInGame) {
    WriteCode(out, static_cast<uint16_t>(RoleCode::kAlreadyHasRole), false);
    return;
  }
  if (session->state != SessionState::kNaming) {
    WriteCode(out, static_cast<uint16_t>(RoleCode::kNoRole), false);
    return;
  }

  std::string raw_name;
  if (!in->Str(&raw_name)) {
    WriteCode(out, static_cast<uint16_t>(RoleCode::kBadRequest), false);
    return;
  }
  const std::string name = TrimRoleName(raw_name);
  if (!IsValidRoleName(name)) {
    WriteCode(out, static_cast<uint16_t>(RoleCode::kBadName), false);
    return;
  }

  if (roles_->LoadByAccountZone(session->account_uuid, session->zone_id).has_value()) {
    WriteCode(out, static_cast<uint16_t>(RoleCode::kAlreadyHasRole), false);
    return;
  }

  const std::optional<Role> role = roles_->Create(session->account_uuid, session->zone_id, name);
  if (!role.has_value()) {
    WriteCode(out, static_cast<uint16_t>(RoleCode::kStorage), false);
    return;
  }

  session->role_uuid = role->uuid;
  session->state = SessionState::kInGame;
  WriteCode(out, static_cast<uint16_t>(RoleCode::kOk), true);
  WriteRoleInfo(*role, out);
}

}  // namespace mgkl
