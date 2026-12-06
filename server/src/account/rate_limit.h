// Fixed-window counters for auth throttling.
//
// State is per server process. Keys are opaque: callers prefix them with the
// action and the IP or normalized identity they protect.
#ifndef MGKL_PKQGO_ACCOUNT_RATE_LIMIT_H_
#define MGKL_PKQGO_ACCOUNT_RATE_LIMIT_H_

#include <cstdint>
#include <map>
#include <mutex>
#include <string>
#include <string_view>

namespace mgkl {

class RateLimiter {
 public:
  // Counts one event for `key` and returns false once the key already reached
  // `limit` inside `window_seconds`. A rejected event is not counted again.
  bool Allow(
      std::string_view key,
      int limit,
      int64_t window_seconds,
      int64_t now
  );

 private:
  struct Window {
    int64_t start = 0;
    int64_t window_seconds = 0;
    int count = 0;
  };

  std::mutex mutex_;
  std::map<std::string, Window, std::less<>> windows_;
};

}  // namespace mgkl

#endif  // MGKL_PKQGO_ACCOUNT_RATE_LIMIT_H_
