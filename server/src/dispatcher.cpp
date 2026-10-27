#include "pkq/dispatcher.hpp"

#include <sstream>

namespace pkq {

void Dispatcher::Register(uint16_t cmd, std::string name, CommandHandler handler) {
  commands_[cmd] = CommandInfo{std::move(name), std::move(handler)};
}

const CommandInfo* Dispatcher::Find(uint16_t cmd) const {
  const auto it = commands_.find(cmd);
  return it == commands_.end() ? nullptr : &it->second;
}

std::string Dispatcher::Describe() const {
  std::ostringstream oss;
  oss << commands_.size() << " commands";
  return oss.str();
}

}  // namespace pkq
