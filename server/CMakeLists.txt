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

# Every third-party dependency is fetched and pinned here: no vendored source
# tree and no submodule. The first configure needs network; later configures
# reuse build/_deps. For an offline build, point FETCHCONTENT_SOURCE_DIR_<NAME>
# at a local copy of each dependency.
include(FetchContent)

# SQLite amalgamation: the official release zip, pinned by SHA-256.
FetchContent_Declare(sqlite
  URL https://sqlite.org/2026/sqlite-amalgamation-3540100.zip
  URL_HASH SHA256=0a9c8e34352dad46006aa82836d5383bff9dc6bc9ce5a60553c05aa30e6ad1f9
  DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
FetchContent_MakeAvailable(sqlite)

add_library(sqlite3 STATIC ${sqlite_SOURCE_DIR}/sqlite3.c)
target_include_directories(sqlite3 PUBLIC ${sqlite_SOURCE_DIR})
target_compile_definitions(sqlite3 PRIVATE SQLITE_THREADSAFE=1)
if(NOT MSVC)
  target_compile_options(sqlite3 PRIVATE -w)
endif()

# libsodium: Argon2id passwd hashing, CSPRNG, digests, and hex/base64 helpers.
# Upstream ships no CMake project, so Windows links the official MinGW-w64
# static build; other platforms use the system library.
if(WIN32)
  FetchContent_Declare(libsodium
    URL https://github.com/jedisct1/libsodium/releases/download/1.0.22-RELEASE/libsodium-1.0.22-mingw.tar.gz
    URL_HASH SHA256=1d99e0afaf27bce664249232e9dc628ae6bb7b49f0ab53ad6db372b028a35d9d
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
  FetchContent_MakeAvailable(libsodium)

  add_library(sodium STATIC IMPORTED)
  set_target_properties(sodium PROPERTIES
    IMPORTED_LOCATION "${libsodium_SOURCE_DIR}/libsodium-win64/lib/libsodium.a")
  target_include_directories(sodium INTERFACE
    "${libsodium_SOURCE_DIR}/libsodium-win64/include")
else()
  find_library(SODIUM_LIBRARY NAMES sodium REQUIRED)
  find_path(SODIUM_INCLUDE_DIR NAMES sodium.h REQUIRED)
  add_library(sodium UNKNOWN IMPORTED)
  set_target_properties(sodium PROPERTIES IMPORTED_LOCATION "${SODIUM_LIBRARY}")
  target_include_directories(sodium INTERFACE "${SODIUM_INCLUDE_DIR}")
endif()

# SQLiteCpp wraps the amalgamation above instead of building its own copy.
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
add_library(SQLite::SQLite3 ALIAS sqlite3)
FetchContent_Declare(SQLiteCpp
  GIT_REPOSITORY https://github.com/SRombauts/SQLiteCpp.git
  GIT_TAG 3.4.0
  GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(SQLiteCpp)

set(SPDLOG_BUILD_ALL OFF CACHE BOOL "" FORCE)
set(SPDLOG_BUILD_EXAMPLE OFF CACHE BOOL "" FORCE)
set(SPDLOG_BUILD_EXAMPLE_HO OFF CACHE BOOL "" FORCE)
set(SPDLOG_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(SPDLOG_BUILD_TESTS_HO OFF CACHE BOOL "" FORCE)
set(SPDLOG_BUILD_BENCH OFF CACHE BOOL "" FORCE)
set(SPDLOG_BUILD_SHARED OFF CACHE BOOL "" FORCE)
set(SPDLOG_INSTALL OFF CACHE BOOL "" FORCE)
FetchContent_Declare(spdlog
  GIT_REPOSITORY https://github.com/gabime/spdlog.git
  GIT_TAG v1.17.0
  GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(spdlog)

add_executable(pkq-ng
  src/main.cpp
  src/log/logger.cpp
  src/mail/mail.cpp
  src/mail/smtp.cpp
  src/store/database.cpp
  src/store/schema.cpp
  src/store/uuid.cpp
  src/account/account.cpp
  src/account/rate_limit.cpp
  src/role/level_curve.cpp
  src/role/role.cpp
  src/role/role_info.cpp
  src/role/zone_config.cpp
  src/net/server.cpp
  src/net/session_registry.cpp
  src/net/tcp.cpp
  src/wire/codec.cpp
  src/wire/frame.cpp
  src/wire/ws.cpp
)
target_include_directories(pkq-ng PRIVATE src)
target_link_libraries(pkq-ng PRIVATE
  sqlite3 SQLiteCpp sodium spdlog::spdlog_header_only)
if(NOT MSVC)
  target_compile_options(pkq-ng PRIVATE -Wall -Wextra -Wpedantic)
endif()

if(WIN32)
  target_link_libraries(pkq-ng PRIVATE ws2_32 advapi32)
endif()
if(MINGW)
  target_link_options(pkq-ng PRIVATE -static)
endif()
