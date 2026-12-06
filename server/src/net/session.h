#ifndef MGKL_PKQGO_NET_SESSION_H_
#define MGKL_PKQGO_NET_SESSION_H_

#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>

#include "store/uuid.h"

namespace mgkl {

enum class SessionState : uint8_t {
  kAnonymous = 0,
  kAuthenticated = 1,
  kNaming = 2,
  kInGame = 3,
  kClosing = 4,
};

struct Session {
  uint64_t id = 0;
  std::string peer;
  intptr_t fd = -1;
  std::atomic<bool> websocket{false};

  SessionState state = SessionState::kAnonymous;
  Uuid account_uuid{};
  Uuid role_uuid{};
  uint32_t zone_id = 0;
  std::string token;
  int64_t expires_at = 0;
  int64_t last_activity = 0;

  // Guards fd while another thread sends a kick and the owner closes it.
  mutable std::mutex socket_mutex;

  // Set by the session that displaces this one. The owning thread stops
  // dispatching as soon as it observes the fence.
  std::atomic<bool> displaced{false};
};

}  // namespace mgkl

#endif  // MGKL_PKQGO_NET_SESSION_H_
