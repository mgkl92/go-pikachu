#include "net/session_registry.h"

#include "net/session.h"

namespace mgkl {

std::shared_ptr<Session> SessionRegistry::Bind(
    const Uuid& account_uuid,
    const std::shared_ptr<Session>& session
) {
  std::lock_guard<std::mutex> lock(mutex_);
  std::shared_ptr<Session>& slot = sessions_[account_uuid];
  std::shared_ptr<Session> displaced = slot;
  slot = session;
  return displaced == session ? nullptr : displaced;
}

void SessionRegistry::Remove(
    const std::shared_ptr<Session>& session
) {
  if (session->account_uuid.IsZero()) return;
  std::lock_guard<std::mutex> lock(mutex_);
  const auto it = sessions_.find(session->account_uuid);
  if (it != sessions_.end() && it->second == session) sessions_.erase(it);
}

size_t SessionRegistry::size() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return sessions_.size();
}

}  // namespace mgkl
