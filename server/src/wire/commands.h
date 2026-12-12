// Command numbers and module-local result codes.
//
// Each business module owns a command range, a payload shape, and a result
// namespace. A reply is request + 1 except for the server-pushed kick.
#ifndef MGKL_PKQGO_WIRE_COMMANDS_H_
#define MGKL_PKQGO_WIRE_COMMANDS_H_

#include <cstdint>

namespace mgkl {

// auth: 0x7E0x
inline constexpr uint16_t kCmdAuthLogin = 0x7E01;
inline constexpr uint16_t kCmdAuthResume = 0x7E03;
inline constexpr uint16_t kCmdAuthHeartbeat = 0x7E05;
inline constexpr uint16_t kCmdAuthLogout = 0x7E07;
inline constexpr uint16_t kCmdAuthKick = 0x7E0F;  // server push
inline constexpr uint16_t kCmdAuthRegisterRequest = 0x7E11;
inline constexpr uint16_t kCmdAuthRegisterVerify = 0x7E13;
inline constexpr uint16_t kCmdAuthPasswdChange = 0x7E21;
inline constexpr uint16_t kCmdAuthPasswdResetRequest = 0x7E23;
inline constexpr uint16_t kCmdAuthPasswdResetVerify = 0x7E25;

// zone: 0x7F0x
inline constexpr uint16_t kCmdZoneList = 0x7F01;
inline constexpr uint16_t kCmdZoneSelect = 0x7F03;
inline constexpr uint16_t kCmdZoneExit = 0x7F05;

// role: 0x800x
inline constexpr uint16_t kCmdRoleInfo = 0x8001;
inline constexpr uint16_t kCmdRoleCreate = 0x8003;

// homeland: 0x514x, the shipped numbers, so the payload is the shipped layout
inline constexpr uint16_t kCmdHomeInfo = 0x5141;  // -> 0x5142

enum class ZoneCode : uint16_t {
  kOk = 0,
  kBadRequest = 1,
  kNotFound = 2,
  kInactive = 3,
  kNoZone = 4,
  kNotAuthenticated = 5,
  kStorage = 6,
};

enum class RoleCode : uint16_t {
  kOk = 0,
  kBadRequest = 1,
  kBadName = 2,
  kAlreadyHasRole = 3,
  kNoRole = 4,
  kNotAuthenticated = 5,
  kStorage = 6,
};

enum class KickReason : uint16_t {
  kAnotherLogin = 1,
  kAnotherResume = 2,
  kAuthTokenExpired = 3,
  kAuthTokenRevoked = 4,
  kServerError = 5,
  kAccountBanned = 6,
};

}  // namespace mgkl

#endif  // MGKL_PKQGO_WIRE_COMMANDS_H_
