// TCP listener. One thread per connection, blocking IO.
//
// One port serves both raw frames and WebSocket clients; the first bytes decide
// which. The session state machine lives here, but account and role data stay
// in their stores.
#ifndef MGKL_PKQGO_NET_SERVER_H_
#define MGKL_PKQGO_NET_SERVER_H_

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "account/account.h"
#include "account/rate_limit.h"
#include "net/session.h"
#include "net/session_registry.h"
#include "net/tcp.h"
#include "role/role.h"
#include "wire/commands.h"
#include "wire/frame.h"

namespace mgkl {

class Mailer;
class Reader;
class Writer;
class ZoneConfig;

class Server {
 public:
  Server(
      AccountStore* accounts,
      RoleStore* roles,
      const ZoneConfig* zones,
      const Mailer* mailer,
      int token_cleanup_seconds
  );
  ~Server();
  Server(
      const Server&
  ) = delete;
  Server& operator=(
      const Server&
  ) = delete;

  bool Start(
      uint16_t port,
      const std::string& bind_addr,
      std::string* err
  );
  void Run();
  void Stop();

  [[nodiscard]] uint16_t port() const {
    return port_;
  }

 private:
  struct Conn;

  enum class DispatchResult {
    kHandled,
    kUnknown,
    kClose,  // close without a reply (a kick has already been sent)
  };

  void Serve(
      Conn* conn
  );
  bool PumpWebSocket(
      Conn* conn
  );
  bool DrainFrames(
      Conn* conn,
      std::vector<uint8_t>* data
  );
  DispatchResult Dispatch(
      const std::shared_ptr<Session>& session,
      const Frame& frame,
      Writer* out,
      bool* close_after_reply,
      std::optional<KickReason>* kick_after_reply
  );

  void OnAuthLogin(
      const std::shared_ptr<Session>& session,
      Reader* in,
      Writer* out
  );
  void OnAuthRegisterRequest(
      const std::shared_ptr<Session>& session,
      Reader* in,
      Writer* out
  );
  void OnAuthRegisterVerify(
      const std::shared_ptr<Session>& session,
      Reader* in,
      Writer* out
  );
  void OnAuthPasswdChange(
      const std::shared_ptr<Session>& session,
      Reader* in,
      Writer* out,
      bool* close_after_reply
  );
  void OnAuthPasswdResetRequest(
      const std::shared_ptr<Session>& session,
      Reader* in,
      Writer* out
  );
  void OnAuthPasswdResetVerify(
      const std::shared_ptr<Session>& session,
      Reader* in,
      Writer* out
  );
  void OnAuthResume(
      const std::shared_ptr<Session>& session,
      Reader* in,
      Writer* out
  );
  void OnAuthHeartbeat(
      const std::shared_ptr<Session>& session,
      Reader* in,
      Writer* out,
      bool* close_after_reply,
      std::optional<KickReason>* kick_after_reply
  );
  void OnAuthLogout(
      const std::shared_ptr<Session>& session,
      Reader* in,
      Writer* out,
      bool* close_after_reply
  );
  void OnZoneList(
      const std::shared_ptr<Session>& session,
      Reader* in,
      Writer* out
  );
  void OnZoneSelect(
      const std::shared_ptr<Session>& session,
      Reader* in,
      Writer* out
  );
  void OnZoneExit(
      const std::shared_ptr<Session>& session,
      Reader* in,
      Writer* out
  );
  void OnRoleInfo(
      const std::shared_ptr<Session>& session,
      Reader* in,
      Writer* out
  );
  void OnRoleCreate(
      const std::shared_ptr<Session>& session,
      Reader* in,
      Writer* out
  );

  void BindSession(
      const std::shared_ptr<Session>& session,
      const Uuid& account_uuid,
      KickReason reason
  );
  void RunTokenCleanup();
  void Displace(
      const std::shared_ptr<Session>& old_session,
      KickReason reason
  );
  bool SendFrame(
      const Session& session,
      uint16_t cmd,
      const Writer& payload
  );
  bool SendKickAndShutdown(
      const std::shared_ptr<Session>& session,
      KickReason reason
  );

  AccountStore* accounts_;
  RoleStore* roles_;
  const ZoneConfig* zones_;
  const Mailer* mailer_;
  SessionRegistry registry_;
  RateLimiter rate_limiter_;
  // Serializes auth token issuance and registry binding so two concurrent logins
  // cannot leave the live socket and the auth token table pointing at each other.
  std::mutex auth_mutex_;
  tcp::Socket listen_fd_ = tcp::kInvalidSocket;
  uint16_t port_ = 0;
  int token_cleanup_seconds_ = 60;
  std::thread cleanup_thread_;
  std::atomic<bool> stopping_{false};
  std::atomic<uint64_t> next_session_id_{1};
};

}  // namespace mgkl

#endif  // MGKL_PKQGO_NET_SERVER_H_
