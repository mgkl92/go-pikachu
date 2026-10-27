// Command dispatch table: request cmd -> handler.
#ifndef PKQ_DISPATCHER_HPP_
#define PKQ_DISPATCHER_HPP_

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <unordered_map>

#include "pkq/domain.hpp"
#include "pkq/ser_buffer.hpp"

namespace pkq {

// The world owns session state; handlers receive the same type.
using SessionContext = SessionState;

// Returns true when the handler produced a response. `out` is a raw payload buffer.
using CommandHandler =
    std::function<bool(SessionContext* session, SerBuffer* in, SerBuffer* out)>;

struct CommandInfo {
  std::string name;
  CommandHandler handler;
};

class Dispatcher {
 public:
  void Register(uint16_t cmd, std::string name, CommandHandler handler);
  [[nodiscard]] const CommandInfo* Find(uint16_t cmd) const;
  [[nodiscard]] size_t size() const { return commands_.size(); }
  [[nodiscard]] std::string Describe() const;

 private:
  std::unordered_map<uint16_t, CommandInfo> commands_;
};

// Registers the commands currently implemented by this skeleton.
void RegisterBuiltinCommands(Dispatcher* dispatcher);

}  // namespace pkq

#endif  // PKQ_DISPATCHER_HPP_
