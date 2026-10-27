#ifndef PKQ_GENERATED_HANDLERS_HPP_
#define PKQ_GENERATED_HANDLERS_HPP_

#include "pkq/dispatcher.hpp"

namespace pkq {

// Registers every command whose id was recovered from the client.
void RegisterGeneratedCommands(Dispatcher* dispatcher);

}  // namespace pkq

#endif  // PKQ_GENERATED_HANDLERS_HPP_
