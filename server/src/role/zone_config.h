#ifndef MGKL_PKQGO_ROLE_ZONE_CONFIG_H_
#define MGKL_PKQGO_ROLE_ZONE_CONFIG_H_

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace mgkl {

struct Zone {
  uint32_t id = 0;
  std::string key;
  std::string name;
  bool active = true;
};

class ZoneConfig {
 public:
  bool Load(
      const std::string& path,
      std::string* err
  );
  [[nodiscard]] const std::vector<Zone>& zones() const {
    return zones_;
  }
  [[nodiscard]] const Zone* Find(
      uint32_t id
  ) const;

 private:
  std::vector<Zone> zones_;
};

}  // namespace mgkl

#endif  // MGKL_PKQGO_ROLE_ZONE_CONFIG_H_
