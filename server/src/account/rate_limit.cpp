#include "account/rate_limit.h"

namespace mgkl {
namespace {

// Keep a key space that a hostile client can grow from turning into a leak.
constexpr size_t kMaxTrackedKeys = 4096;

}  // namespace

bool RateLimiter::Allow(
    std::string_view key,
    int limit,
    int64_t window_seconds,
    int64_t now
) {
  if (limit <= 0 || window_seconds <= 0) return true;

  std::lock_guard<std::mutex> lock(mutex_);
  if (windows_.size() >= kMaxTrackedKeys) {
    for (auto it = windows_.begin(); it != windows_.end();) {
      if (now - it->second.start >= it->second.window_seconds) {
        it = windows_.erase(it);
      } else {
        ++it;
      }
    }
    // Still full of live windows: drop the oldest entry rather than grow.
    if (windows_.size() >= kMaxTrackedKeys) windows_.erase(windows_.begin());
  }

  auto [it, inserted] = windows_.try_emplace(std::string(key));
  Window& window = it->second;
  if (inserted || now - window.start >= window_seconds) {
    window.start = now;
    window.window_seconds = window_seconds;
    window.count = 1;
    return true;
  }
  if (window.count >= limit) return false;
  ++window.count;
  return true;
}

}  // namespace mgkl
