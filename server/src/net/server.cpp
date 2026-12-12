#include "net/server.h"

#include <spdlog/spdlog.h>

#include <algorithm>
#include <chrono>
#include <ctime>
#include <optional>
#include <span>
#include <thread>
#include <utility>
#include <vector>

#include "mail/mail.h"
#include "net/tcp.h"
#include "role/level_curve.h"
#include "role/zone_config.h"
#include "wire/codec.h"
#include "wire/ws.h"

namespace mgkl {
namespace {

constexpr int kRecvTimeoutMs = 1000;
constexpr int kPreAuthTimeoutSeconds = 10;
constexpr int kIdleTimeoutSeconds = 60;

// Auth throttling defaults. In-memory and per process; a restart clears every
// window. --limit overrides any single entry at startup.
constexpr int kLoginIpLimit = 30;
constexpr int kLoginEmailLimit = 10;
constexpr int64_t kLoginWindowSeconds = 300;
constexpr int kRegisterIpLimit = 30;
constexpr int kRegisterEmailLimit = 10;
constexpr int64_t kRegisterWindowSeconds = 600;
constexpr int kResumeIpLimit = 60;
constexpr int64_t kResumeWindowSeconds = 300;
constexpr int kPasswdIpLimit = 30;
constexpr int kPasswdAccountLimit = 10;
constexpr int64_t kPasswdWindowSeconds = 300;
constexpr int kResetIpLimit = 30;
constexpr int kResetEmailLimit = 10;
constexpr int64_t kResetWindowSeconds = 600;

std::string PeerIp(
    const std::string& peer
) {
  const size_t colon = peer.rfind(':');
  return colon == std::string::npos ? peer : peer.substr(0, colon);
}

const char* KickReasonName(
    KickReason reason
) {
  switch (reason) {
    case KickReason::kAnotherLogin:
      return "another-login";
    case KickReason::kAnotherResume:
      return "another-resume";
    case KickReason::kAuthTokenExpired:
      return "token-expired";
    case KickReason::kAuthTokenRevoked:
      return "token-revoked";
    case KickReason::kServerError:
      return "server-error";
    case KickReason::kAccountBanned:
      return "account-banned";
  }
  return "unknown";
}

// One greppable key=value line per auth or session event. Callers pass only
// opaque identifiers; passwds, raw tokens, and verification codes never reach
// the log.
void Audit(
    const char* event,
    const char* result,
    const std::string& detail = {}
) {
  if (detail.empty()) {
    spdlog::info("[audit] event={} result={}", event, result);
  } else {
    spdlog::info("[audit] event={} result={} {}", event, result, detail);
  }
}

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
  tcp::Socket fd = tcp::kInvalidSocket;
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
    const ZoneConfig* zones,
    const LevelCurve* levels,
    const Mailer* mailer,
    int token_cleanup_seconds,
    int stats_interval_seconds
) : accounts_(accounts),
    roles_(roles),
    zones_(zones),
    levels_(levels),
    mailer_(mailer),
    token_cleanup_seconds_(token_cleanup_seconds),
    stats_interval_seconds_(stats_interval_seconds),
    limits_{
        {"login-ip", {kLoginIpLimit, kLoginWindowSeconds}},
        {"login-email", {kLoginEmailLimit, kLoginWindowSeconds}},
        {"register-ip", {kRegisterIpLimit, kRegisterWindowSeconds}},
        {"register-email", {kRegisterEmailLimit, kRegisterWindowSeconds}},
        {"resume-ip", {kResumeIpLimit, kResumeWindowSeconds}},
        {"passwd-ip", {kPasswdIpLimit, kPasswdWindowSeconds}},
        {"passwd-account", {kPasswdAccountLimit, kPasswdWindowSeconds}},
        {"reset-ip", {kResetIpLimit, kResetWindowSeconds}},
        {"reset-email", {kResetEmailLimit, kResetWindowSeconds}},
    } {}

uint64_t Server::ExpToNext(
    const Role& role
) const {
  // No curve loaded means the exp bar has no denominator; the client draws it
  // empty rather than inventing a curve.
  if (levels_ == nullptr) return 0;
  return levels_->ExpToNext(role.level);
}

bool Server::ConfigureLimit(
    const std::string& name,
    int limit,
    int64_t window_seconds
) {
  const auto it = limits_.find(name);
  if (it == limits_.end()) return false;
  it->second = Limit{limit, window_seconds};
  return true;
}

const Server::Limit& Server::LimitFor(
    const char* name
) const {
  return limits_.at(name);
}

Server::~Server() {
  Stop();
}

bool Server::Start(
    uint16_t port,
    const std::string& bind_addr,
    std::string* err
) {
  const tcp::Socket fd = tcp::Listen(port, bind_addr, err);
  if (fd == tcp::kInvalidSocket) return false;
  listen_fd_ = fd;
  port_ = port;
  if (token_cleanup_seconds_ > 0 || stats_interval_seconds_ > 0) {
    cleanup_thread_ = std::thread([this]() { RunMaintenance(); });
  }
  return true;
}

void Server::Run() {
  while (!stopping_.load()) {
    std::string peer;
    const tcp::Socket fd = tcp::Accept(listen_fd_, &peer);
    if (fd == tcp::kInvalidSocket) {
      if (stopping_.load()) break;
      continue;
    }

    auto conn = std::make_unique<Conn>();
    conn->fd = fd;
    conn->peer = peer;
    metrics_.connections.fetch_add(1);
    tcp::SetRecvTimeout(fd, kRecvTimeoutMs);
    conn->session = std::make_shared<Session>();
    conn->session->id = next_session_id_.fetch_add(1);
    conn->session->peer = conn->peer;
    conn->session->fd = fd;
    conn->session->last_activity = static_cast<int64_t>(std::time(nullptr));

    spdlog::info("[net] open  {} session={}", conn->peer, conn->session->id);
    std::thread([self = shared_from_this(), conn = std::move(conn)]() mutable {
      self->Serve(conn.get());
    }).detach();
  }
}

void Server::Stop() {
  stopping_.store(true);
  if (listen_fd_ != tcp::kInvalidSocket) {
    tcp::Close(listen_fd_);
    listen_fd_ = tcp::kInvalidSocket;
  }
  if (cleanup_thread_.joinable()) cleanup_thread_.join();
}

void Server::RunMaintenance() {
  int64_t cleanup_remaining_ms =
      token_cleanup_seconds_ > 0 ? static_cast<int64_t>(token_cleanup_seconds_) * 1000 : -1;
  int64_t stats_remaining_ms =
      stats_interval_seconds_ > 0 ? static_cast<int64_t>(stats_interval_seconds_) * 1000 : -1;
  while (!stopping_.load()) {
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    if (stopping_.load()) break;

    if (cleanup_remaining_ms > 0) {
      cleanup_remaining_ms -= 200;
      if (cleanup_remaining_ms <= 0) {
        cleanup_remaining_ms = static_cast<int64_t>(token_cleanup_seconds_) * 1000;
        const int removed = accounts_->DeleteExpiredTokens(std::time(nullptr));
        if (removed > 0) spdlog::info("[auth] removed {} expired tokens", removed);
      }
    }
    if (stats_remaining_ms > 0) {
      stats_remaining_ms -= 200;
      if (stats_remaining_ms <= 0) {
        stats_remaining_ms = static_cast<int64_t>(stats_interval_seconds_) * 1000;
        LogMetrics();
      }
    }
  }
}

void Server::LogMetrics() {
  const uint64_t argon2_calls = metrics_.argon2_calls.load();
  const double argon2_avg_ms =
      argon2_calls == 0
          ? 0.0
          : static_cast<double>(metrics_.argon2_ms.load()) /
                static_cast<double>(argon2_calls);
  spdlog::info(
      "[metrics] connections={} live_sessions={} login_ok={} login_refused={} "
      "login_limited={} register_ok={} reset_ok={} kicks={} kick_another={} "
      "kick_expired={} kick_banned={} argon2_calls={} argon2_avg_ms={:.1f}",
      metrics_.connections.load(),
      registry_.size(),
      metrics_.logins_ok.load(),
      metrics_.logins_refused.load(),
      metrics_.logins_limited.load(),
      metrics_.registers_ok.load(),
      metrics_.resets_ok.load(),
      metrics_.kicks.load(),
      metrics_.kicks_another.load(),
      metrics_.kicks_expired.load(),
      metrics_.kicks_banned.load(),
      argon2_calls,
      argon2_avg_ms
  );
}

void Server::Serve(
    Conn* conn
) {
  uint8_t chunk[8192];
  for (;;) {
    if (conn->session->displaced.load()) break;
    const int received = tcp::RecvRaw(conn->fd, chunk, sizeof(chunk));
    if (received <= 0) {
      if (received < 0 && tcp::IsRecvTimeout()) {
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
        if (!tcp::SendAll(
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
      tcp::Close(conn->session->fd);
      conn->session->fd = -1;
    }
  }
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
      if (!tcp::SendAll(conn->fd, pong.data(), pong.size())) return false;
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
    std::optional<KickReason> kick_after_reply;
    const DispatchResult result =
        Dispatch(conn->session, frame, &payload, &close_after_reply, &kick_after_reply);
    if (result == DispatchResult::kClose) return false;
    if (result == DispatchResult::kUnknown) {
      spdlog::warn("[cmd] 0x{:04X} from {} has no handler", frame.cmd, conn->peer);
      continue;
    }

    if (!SendFrame(*conn->session, static_cast<uint16_t>(frame.cmd + 1), payload)) return false;
    if (kick_after_reply.has_value()) {
      SendKickAndShutdown(conn->session, *kick_after_reply);
      return false;
    }
    if (close_after_reply) return false;
  }
  data->erase(data->begin(), data->begin() + offset);
  return true;
}

Server::DispatchResult Server::Dispatch(
    const std::shared_ptr<Session>& session,
    const Frame& frame,
    Writer* out,
    bool* close_after_reply,
    std::optional<KickReason>* kick_after_reply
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
      OnAuthHeartbeat(session, &in, out, close_after_reply, kick_after_reply);
      break;
    case kCmdAuthLogout:
      OnAuthLogout(session, &in, out, close_after_reply);
      break;
    case kCmdAuthRegisterRequest:
      OnAuthRegisterRequest(session, &in, out);
      break;
    case kCmdAuthRegisterVerify:
      OnAuthRegisterVerify(session, &in, out);
      break;
    case kCmdAuthPasswdChange:
      OnAuthPasswdChange(session, &in, out, close_after_reply);
      break;
    case kCmdAuthPasswdResetRequest:
      OnAuthPasswdResetRequest(session, &in, out);
      break;
    case kCmdAuthPasswdResetVerify:
      OnAuthPasswdResetVerify(session, &in, out);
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
    case kCmdHomeInfo:
      OnHomeInfo(session, &in, out);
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
  return tcp::SendAll(session.fd, wire.data(), wire.size());
}

bool Server::SendKickAndShutdown(
    const std::shared_ptr<Session>& session,
    KickReason reason
) {
  std::lock_guard<std::mutex> lock(session->socket_mutex);
  if (session->fd < 0) return false;

  metrics_.kicks.fetch_add(1);
  switch (reason) {
    case KickReason::kAnotherLogin:
    case KickReason::kAnotherResume:
      metrics_.kicks_another.fetch_add(1);
      break;
    case KickReason::kAuthTokenExpired:
      metrics_.kicks_expired.fetch_add(1);
      break;
    case KickReason::kAccountBanned:
      metrics_.kicks_banned.fetch_add(1);
      break;
    default:
      break;
  }
  Audit(
      "kick",
      "sent",
      std::string("reason=") + KickReasonName(reason) +
          " session=" + std::to_string(session->id)
  );

  Writer payload;
  payload.U16(static_cast<uint16_t>(reason));
  std::vector<uint8_t> wire = EncodeServerFrame(kCmdAuthKick, payload.bytes());
  if (session->websocket.load()) wire = EncodeWsFrame(kWsOpBinary, wire);
  const bool sent = tcp::SendAll(session->fd, wire.data(), wire.size());
  tcp::Shutdown(session->fd);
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
  const std::string peer_ip = PeerIp(session->peer);
  const Limit& ip_limit = LimitFor("login-ip");
  if (!rate_limiter_.Allow(
          "login:ip:" + peer_ip, ip_limit.limit, ip_limit.window_seconds, now
      )) {
    metrics_.logins_limited.fetch_add(1);
    Audit("login", "limited", "ip=" + peer_ip);
    WriteAuthCode(out, AuthCode::kRateLimited);
    return;
  }
  const std::string normalized = NormalizeIdentityEmail(email);
  const Limit& email_limit = LimitFor("login-email");
  if (!normalized.empty() &&
      !rate_limiter_.Allow(
          "login:email:" + normalized, email_limit.limit, email_limit.window_seconds, now
      )) {
    metrics_.logins_limited.fetch_add(1);
    Audit("login", "limited", "ip=" + peer_ip);
    WriteAuthCode(out, AuthCode::kRateLimited);
    return;
  }

  Uuid account_uuid;
  std::string error_detail;
  const auto argon2_started = std::chrono::steady_clock::now();
  AuthCode code = accounts_->Authenticate(email, passwd, now, &account_uuid, &error_detail);
  metrics_.argon2_calls.fetch_add(1);
  metrics_.argon2_ms.fetch_add(static_cast<uint64_t>(
      std::chrono::duration_cast<std::chrono::milliseconds>(
          std::chrono::steady_clock::now() - argon2_started
      )
          .count()
  ));
  if (code != AuthCode::kOk) {
    metrics_.logins_refused.fetch_add(1);
    WriteAuthCode(out, code);
    Audit("login", "refused", "reason=\"" + error_detail + "\" ip=" + peer_ip);
    return;
  }

  AuthToken auth_token;
  {
    // Token issuance and binding are one ordered step per account. The slow
    // Argon2 check above already ran without this lock.
    std::lock_guard<std::mutex> auth_lock(auth_mutex_);
    code = accounts_->IssueToken(account_uuid, now, &auth_token);
    if (code == AuthCode::kOk) {
      session->account_uuid = account_uuid;
      session->token = auth_token.token;
      session->expires_at = auth_token.expires_at;
      session->state = SessionState::kAuthenticated;
      BindSession(session, account_uuid, KickReason::kAnotherLogin);
    }
  }
  WriteAuthCode(out, code);
  if (code != AuthCode::kOk) {
    metrics_.logins_refused.fetch_add(1);
    Audit("login", "refused", "reason=token-issue ip=" + peer_ip);
    return;
  }

  out->Str(auth_token.token);
  out->U64(static_cast<uint64_t>(auth_token.expires_at));
  out->U64(static_cast<uint64_t>(now));
  metrics_.logins_ok.fetch_add(1);
  Audit("login", "ok", "account=" + account_uuid.ToHex() + " ip=" + peer_ip);
}

void Server::OnAuthRegisterRequest(
    const std::shared_ptr<Session>& session,
    Reader* in,
    Writer* out
) {
  if (session->state != SessionState::kAnonymous) {
    WriteAuthCode(out, AuthCode::kAlreadyAuthenticated);
    return;
  }

  std::string email;
  if (!in->Str(&email)) {
    WriteAuthCode(out, AuthCode::kBadRequest);
    return;
  }
  if (mailer_ == nullptr || !mailer_->enabled()) {
    WriteAuthCode(out, AuthCode::kMailUnavailable);
    return;
  }

  const int64_t now = static_cast<int64_t>(std::time(nullptr));
  const std::string peer_ip = PeerIp(session->peer);
  const Limit& ip_limit = LimitFor("register-ip");
  if (!rate_limiter_.Allow(
          "register:ip:" + peer_ip, ip_limit.limit, ip_limit.window_seconds, now
      )) {
    Audit("register", "limited", "ip=" + peer_ip);
    WriteAuthCode(out, AuthCode::kRateLimited);
    return;
  }

  RegistrationTicket ticket;
  RegistrationStart start = RegistrationStart::kCodeIssued;
  const AuthCode code = accounts_->BeginRegistration(email, now, &ticket, &start);
  if (code != AuthCode::kOk) {
    Audit("register", "refused", "ip=" + peer_ip);
    WriteAuthCode(out, code);
    return;
  }

  // The reply is identical whether the identity exists or not; only the mail
  // that goes out differs.
  std::string mail_error;
  const bool sent =
      start == RegistrationStart::kCodeIssued
          ? mailer_->SendVerificationCode(ticket.email, ticket.code, ticket.expires_at, &mail_error)
          : mailer_->SendAlreadyRegistered(ticket.email, &mail_error);
  if (!sent) {
    accounts_->CancelRegistration(ticket.email);
    spdlog::error("[auth] register mail failed: {}", mail_error);
    Audit("register", "mail-failed", "ip=" + peer_ip);
    WriteAuthCode(out, AuthCode::kMailUnavailable);
    return;
  }

  WriteAuthCode(out, AuthCode::kOk);
  Audit("register", "requested", "ip=" + peer_ip);
}

void Server::OnAuthRegisterVerify(
    const std::shared_ptr<Session>& session,
    Reader* in,
    Writer* out
) {
  if (session->state != SessionState::kAnonymous) {
    WriteAuthCode(out, AuthCode::kAlreadyAuthenticated);
    return;
  }

  std::string email;
  std::string code_text;
  std::string passwd;
  if (!in->Str(&email) || !in->Str(&code_text) || !in->Str(&passwd)) {
    WriteAuthCode(out, AuthCode::kBadRequest);
    return;
  }

  const int64_t now = static_cast<int64_t>(std::time(nullptr));
  const std::string peer_ip = PeerIp(session->peer);
  const Limit& ip_limit = LimitFor("register-ip");
  if (!rate_limiter_.Allow(
          "register:ip:" + peer_ip, ip_limit.limit, ip_limit.window_seconds, now
      )) {
    Audit("register", "limited", "ip=" + peer_ip);
    WriteAuthCode(out, AuthCode::kRateLimited);
    return;
  }
  const std::string normalized = NormalizeIdentityEmail(email);
  const Limit& email_limit = LimitFor("register-email");
  if (!normalized.empty() &&
      !rate_limiter_.Allow(
          "verify:email:" + normalized, email_limit.limit, email_limit.window_seconds, now
      )) {
    Audit("register", "limited", "ip=" + peer_ip);
    WriteAuthCode(out, AuthCode::kRateLimited);
    return;
  }

  // CompleteRegistration hashes the passwd, so it runs outside auth_mutex_.
  AuthToken auth_token;
  const AuthCode code =
      accounts_->CompleteRegistration(email, code_text, passwd, now, &auth_token);
  if (code != AuthCode::kOk) {
    WriteAuthCode(out, code);
    if (code != AuthCode::kVerificationInvalid) {
      Audit("register", "refused", "reason=" + std::to_string(static_cast<int>(code)));
    }
    return;
  }

  {
    std::lock_guard<std::mutex> auth_lock(auth_mutex_);
    session->account_uuid = auth_token.account_uuid;
    session->token = auth_token.token;
    session->expires_at = auth_token.expires_at;
    session->state = SessionState::kAuthenticated;
    BindSession(session, auth_token.account_uuid, KickReason::kAnotherLogin);
  }

  WriteAuthCode(out, code);
  out->Str(auth_token.token);
  out->U64(static_cast<uint64_t>(auth_token.expires_at));
  out->U64(static_cast<uint64_t>(now));
  metrics_.registers_ok.fetch_add(1);
  Audit("register", "ok", "account=" + auth_token.account_uuid.ToHex());
}

void Server::OnAuthPasswdChange(
    const std::shared_ptr<Session>& session,
    Reader* in,
    Writer* out,
    bool* close_after_reply
) {
  if (session->state == SessionState::kAnonymous) {
    WriteAuthCode(out, AuthCode::kAuthTokenRejected);
    *close_after_reply = true;
    return;
  }

  std::string current_passwd;
  std::string new_passwd;
  if (!in->Str(&current_passwd) || !in->Str(&new_passwd)) {
    WriteAuthCode(out, AuthCode::kBadRequest);
    return;
  }

  const int64_t now = static_cast<int64_t>(std::time(nullptr));
  const Limit& ip_limit = LimitFor("passwd-ip");
  const Limit& account_limit = LimitFor("passwd-account");
  if (!rate_limiter_.Allow(
          "passwd:ip:" + PeerIp(session->peer),
          ip_limit.limit,
          ip_limit.window_seconds,
          now
      ) ||
      !rate_limiter_.Allow(
          "passwd:account:" + session->account_uuid.ToHex(),
          account_limit.limit,
          account_limit.window_seconds,
          now
      )) {
    Audit("passwd", "limited", "account=" + session->account_uuid.ToHex());
    WriteAuthCode(out, AuthCode::kRateLimited);
    return;
  }

  const AuthCode code = accounts_->ChangePasswd(
      session->account_uuid, current_passwd, new_passwd, now
  );
  WriteAuthCode(out, code);
  if (code != AuthCode::kOk) {
    Audit("passwd", "refused", "reason=" + std::to_string(static_cast<int>(code)));
    return;
  }

  // Every token is gone; this socket closes and the client logs in again.
  registry_.Remove(session);
  session->state = SessionState::kClosing;
  session->token.clear();
  *close_after_reply = true;
  Audit("passwd", "ok", "account=" + session->account_uuid.ToHex());
}

void Server::OnAuthPasswdResetRequest(
    const std::shared_ptr<Session>& session,
    Reader* in,
    Writer* out
) {
  if (session->state != SessionState::kAnonymous) {
    WriteAuthCode(out, AuthCode::kAlreadyAuthenticated);
    return;
  }

  std::string email;
  if (!in->Str(&email)) {
    WriteAuthCode(out, AuthCode::kBadRequest);
    return;
  }
  if (mailer_ == nullptr || !mailer_->enabled()) {
    WriteAuthCode(out, AuthCode::kMailUnavailable);
    return;
  }

  const int64_t now = static_cast<int64_t>(std::time(nullptr));
  const std::string peer_ip = PeerIp(session->peer);
  const Limit& ip_limit = LimitFor("reset-ip");
  if (!rate_limiter_.Allow(
          "reset:ip:" + peer_ip, ip_limit.limit, ip_limit.window_seconds, now
      )) {
    Audit("reset", "limited", "ip=" + peer_ip);
    WriteAuthCode(out, AuthCode::kRateLimited);
    return;
  }

  RegistrationTicket ticket;
  bool send_code = false;
  const AuthCode code = accounts_->BeginPasswdReset(email, now, &ticket, &send_code);
  if (code != AuthCode::kOk) {
    Audit("reset", "refused", "ip=" + peer_ip);
    WriteAuthCode(out, code);
    return;
  }

  // An unknown identity answers kOk and gets no mail, matching registration's
  // refusal to disclose whether an address exists.
  if (send_code) {
    std::string mail_error;
    if (!mailer_->SendPasswdResetCode(
            ticket.email, ticket.code, ticket.expires_at, &mail_error
        )) {
      accounts_->CancelPasswdReset(ticket.email);
      spdlog::error("[auth] reset mail failed: {}", mail_error);
      Audit("reset", "mail-failed", "ip=" + peer_ip);
      WriteAuthCode(out, AuthCode::kMailUnavailable);
      return;
    }
  }

  WriteAuthCode(out, AuthCode::kOk);
  Audit("reset", "requested", "ip=" + peer_ip);
}

void Server::OnAuthPasswdResetVerify(
    const std::shared_ptr<Session>& session,
    Reader* in,
    Writer* out
) {
  if (session->state != SessionState::kAnonymous) {
    WriteAuthCode(out, AuthCode::kAlreadyAuthenticated);
    return;
  }

  std::string email;
  std::string code_text;
  std::string new_passwd;
  if (!in->Str(&email) || !in->Str(&code_text) || !in->Str(&new_passwd)) {
    WriteAuthCode(out, AuthCode::kBadRequest);
    return;
  }

  const int64_t now = static_cast<int64_t>(std::time(nullptr));
  const std::string peer_ip = PeerIp(session->peer);
  const Limit& ip_limit = LimitFor("reset-ip");
  if (!rate_limiter_.Allow(
          "reset:ip:" + peer_ip, ip_limit.limit, ip_limit.window_seconds, now
      )) {
    Audit("reset", "limited", "ip=" + peer_ip);
    WriteAuthCode(out, AuthCode::kRateLimited);
    return;
  }
  const std::string normalized = NormalizeIdentityEmail(email);
  const Limit& email_limit = LimitFor("reset-email");
  if (!normalized.empty() &&
      !rate_limiter_.Allow(
          "reset:email:" + normalized,
          email_limit.limit,
          email_limit.window_seconds,
          now
      )) {
    Audit("reset", "limited", "ip=" + peer_ip);
    WriteAuthCode(out, AuthCode::kRateLimited);
    return;
  }

  const AuthCode code =
      accounts_->CompletePasswdReset(email, code_text, new_passwd, now);
  WriteAuthCode(out, code);
  if (code == AuthCode::kOk) {
    metrics_.resets_ok.fetch_add(1);
    Audit("reset", "ok", "ip=" + peer_ip);
  } else if (code != AuthCode::kVerificationInvalid) {
    Audit("reset", "refused", "reason=" + std::to_string(static_cast<int>(code)));
  }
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
  const Limit& ip_limit = LimitFor("resume-ip");
  if (!rate_limiter_.Allow(
          "resume:ip:" + PeerIp(session->peer),
          ip_limit.limit,
          ip_limit.window_seconds,
          now
      )) {
    Audit("resume", "limited", "ip=" + PeerIp(session->peer));
    WriteAuthCode(out, AuthCode::kRateLimited);
    return;
  }

  AuthToken auth_token;
  AuthCode code;
  {
    std::lock_guard<std::mutex> auth_lock(auth_mutex_);
    code = accounts_->Resume(token, now, &auth_token);
    if (code == AuthCode::kOk) {
      session->account_uuid = auth_token.account_uuid;
      session->token = auth_token.token;
      session->expires_at = auth_token.expires_at;
      session->state = SessionState::kAuthenticated;
      BindSession(session, auth_token.account_uuid, KickReason::kAnotherResume);
    }
  }
  WriteAuthCode(out, code);
  if (code != AuthCode::kOk) {
    Audit("resume", "refused", "reason=" + std::to_string(static_cast<int>(code)));
    return;
  }

  out->Str(auth_token.token);
  out->U64(static_cast<uint64_t>(auth_token.expires_at));
  Audit("resume", "ok", "account=" + auth_token.account_uuid.ToHex());
}

void Server::OnAuthHeartbeat(
    const std::shared_ptr<Session>& session,
    Reader* in,
    Writer* out,
    bool* close_after_reply,
    std::optional<KickReason>* kick_after_reply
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
    if (code == AuthCode::kAccountDisabled) {
      *kick_after_reply = KickReason::kAccountBanned;
    } else if (code == AuthCode::kAuthTokenRejected) {
      *kick_after_reply = KickReason::kAuthTokenRevoked;
    } else if (code == AuthCode::kIdentityNotVerified) {
      // The store already dropped the token; tell the client why.
      *kick_after_reply = KickReason::kAuthTokenRevoked;
    }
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
  Audit("logout", "ok", "account=" + session->account_uuid.ToHex());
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
  WriteRoleInfo(*role, ExpToNext(*role), out);
}

void Server::OnHomeInfo(
    const std::shared_ptr<Session>& session,
    Reader* in,
    Writer* out
) {
  (void)in;
  if (session->state != SessionState::kInGame) {
    WriteCode(out, static_cast<uint16_t>(RoleCode::kNoRole), false);
    return;
  }
  std::vector<Building> buildings = roles_->LoadBuildings(session->role_uuid);
  for (const uint16_t kind : kBuildingKinds) {
    const bool known = std::any_of(
        buildings.begin(), buildings.end(), [kind](const Building& b) { return b.kind == kind; }
    );
    if (!known) buildings.push_back({kind, 0});
  }
  std::sort(
      buildings.begin(), buildings.end(), [](const Building& a, const Building& b) {
        return a.kind < b.kind;
      }
  );
  WriteHomeInfo(buildings, out);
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
  WriteRoleInfo(*role, ExpToNext(*role), out);
}

}  // namespace mgkl
