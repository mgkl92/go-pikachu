cmake_minimum_required(VERSION 3.20)
project(pkq_ng C CXX)

# Generate compile_commands.json for clangd, cpptools, and other editors.
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Debug)
endif()

add_library(sqlite3 STATIC third_party/sqlite/sqlite3.c)
target_include_directories(sqlite3 PUBLIC third_party/sqlite)
target_compile_definitions(sqlite3 PRIVATE SQLITE_THREADSAFE=1)
if(NOT MSVC)
  target_compile_options(sqlite3 PRIVATE -w)
endif()

# libsodium: Argon2id password hashing, CSPRNG, and hex helpers. Windows uses
# the official MinGW-w64 static build; other platforms use the system library.
if(WIN32)
  add_library(sodium STATIC IMPORTED)
  set_target_properties(sodium PROPERTIES
    IMPORTED_LOCATION "${CMAKE_CURRENT_SOURCE_DIR}/third_party/libsodium/lib/libsodium.a")
  target_include_directories(sodium INTERFACE
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/libsodium/include")
else()
  find_library(SODIUM_LIBRARY NAMES sodium REQUIRED)
  find_path(SODIUM_INCLUDE_DIR NAMES sodium.h REQUIRED)
  add_library(sodium UNKNOWN IMPORTED)
  set_target_properties(sodium PROPERTIES IMPORTED_LOCATION "${SODIUM_LIBRARY}")
  target_include_directories(sodium INTERFACE "${SODIUM_INCLUDE_DIR}")
endif()

# spdlog, vendored header-only at third_party/spdlog.
add_library(spdlog INTERFACE)
target_include_directories(spdlog SYSTEM INTERFACE
  "${CMAKE_CURRENT_SOURCE_DIR}/third_party/spdlog/include")

# SQLiteCpp, vendored at third_party/SQLiteCpp. It uses the sqlite3 target above
# instead of building a second copy of SQLite.
add_library(SQLite::SQLite3 ALIAS sqlite3)
set(SQLITECPP_INTERNAL_SQLITE OFF CACHE BOOL "" FORCE)
set(SQLITECPP_FIND_SQLITE OFF CACHE BOOL "" FORCE)
set(SQLITECPP_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(SQLITECPP_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(SQLITECPP_INSTALL OFF CACHE BOOL "" FORCE)
set(SQLITECPP_INCLUDE_SCRIPT OFF CACHE BOOL "" FORCE)
set(SQLITECPP_RUN_CPPLINT OFF CACHE BOOL "" FORCE)
set(SQLITECPP_RUN_CPPCHECK OFF CACHE BOOL "" FORCE)
set(SQLITECPP_RUN_DOXYGEN OFF CACHE BOOL "" FORCE)
set(SQLITE_ENABLE_COLUMN_METADATA OFF CACHE BOOL "" FORCE)
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
add_subdirectory(third_party/SQLiteCpp)

add_executable(pkq-ng
  src/main.cpp
  src/log/logger.cpp
  src/store/database.cpp
  src/store/schema.cpp
  src/store/uuid.cpp
  src/account/account.cpp
  src/role/role.cpp
  src/role/role_info.cpp
  src/role/zone_config.cpp
  src/net/server.cpp
  src/net/session_registry.cpp
  src/wire/codec.cpp
  src/wire/frame.cpp
  src/wire/ws.cpp
)
target_include_directories(pkq-ng PRIVATE src)
target_link_libraries(pkq-ng PRIVATE sqlite3 SQLiteCpp sodium spdlog)
if(NOT MSVC)
  target_compile_options(pkq-ng PRIVATE -Wall -Wextra -Wpedantic)
endif()

if(WIN32)
  target_link_libraries(pkq-ng PRIVATE ws2_32 advapi32)
endif()
if(MINGW)
  target_link_options(pkq-ng PRIVATE -static)
endif()
