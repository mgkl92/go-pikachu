#ifndef MGKL_PKQGO_NET_SESSION_REGISTRY_H_
#define MGKL_PKQGO_NET_SESSION_REGISTRY_H_

#include <cstddef>
#include <map>
#include <memory>
#include <mutex>

#include "store/uuid.h"

namespace mgkl {

struct Session;

// One live socket per account, across all zones. The registry only records the
// relationship; the caller decides how to displace the returned old session.
// Sessions are shared with their connection thread so displacement can never
// observe a freed Session.
class SessionRegistry {
 public:
  std::shared_ptr<Session> Bind(
      const Uuid& account_uuid,
      const std::shared_ptr<Session>& session
  );
  void Remove(
      const std::shared_ptr<Session>& session
  );
  [[nodiscard]] size_t size() const;

 private:
  mutable std::mutex mutex_;
  std::map<Uuid, std::shared_ptr<Session>> sessions_;
};

}  // namespace mgkl

#endif  // MGKL_PKQGO_NET_SESSION_REGISTRY_H_
