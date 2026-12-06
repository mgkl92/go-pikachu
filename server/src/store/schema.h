#ifndef MGKL_PKQGO_STORE_SCHEMA_H_
#define MGKL_PKQGO_STORE_SCHEMA_H_

#include <string>

namespace mgkl {

class Database;

// Creates the current schema or upgrades it in place. Version 1 auth tickets
// are renamed to auth tokens, version 2 gains the pending-registration table,
// version 3 keeps tokens only as SHA-256 digests (dropping old plaintext
// tokens), and older pre-rewrite tables are dropped because their
// guest/name/single-role data has no UUID identity and cannot be migrated.
bool Migrate(
    Database* database,
    std::string* err
);

}  // namespace mgkl

#endif  // MGKL_PKQGO_STORE_SCHEMA_H_
