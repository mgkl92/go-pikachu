#ifndef PKQGO_SERVER_SRC_BASE_UINT128_H_
#define PKQGO_SERVER_SRC_BASE_UINT128_H_

#include <cstdint>

namespace mkgl::pkqgo::base {

struct UInt128 {
  uint64_t high = 0;
  uint64_t low = 0;
};

}  // namespace mkgl::pkqgo::base

#endif  // PKQGO_SERVER_SRC_BASE_UINT128_H_
