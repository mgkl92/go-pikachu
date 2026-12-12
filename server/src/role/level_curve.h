// The role level curve, as shipped in `role_level_exp` (600 rows).
//
// `role.exp` is progress inside the current level, so the exp bar the client
// draws is exp / exp_to_next(level). The table is data, not code: it lives in
// config/role_level_exp.conf so a different curve can be dropped in without a
// rebuild.
#ifndef MGKL_PKQGO_ROLE_LEVEL_CURVE_H_
#define MGKL_PKQGO_ROLE_LEVEL_CURVE_H_

#include <cstdint>
#include <string>
#include <vector>

namespace mgkl {

class LevelCurve {
 public:
  // Parses `<level>|<exp>` lines, one per level starting at 1, ascending and
  // strictly increasing. Returns false and fills `err` on the first bad line.
  bool Load(
      const std::string& path,
      std::string* err
  );

  // Exp needed to leave `level`. Zero past the last level the table covers.
  [[nodiscard]] uint64_t ExpToNext(
      uint16_t level
  ) const;

  [[nodiscard]] uint16_t max_level() const {
    return static_cast<uint16_t>(exp_to_next_.size());
  }

 private:
  std::vector<uint64_t> exp_to_next_;
};

}  // namespace mgkl

#endif  // MGKL_PKQGO_ROLE_LEVEL_CURVE_H_
