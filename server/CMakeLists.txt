cmake_minimum_required(VERSION 3.20)
project(pkq_server CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

add_library(pkq_core
  src/ser_buffer.cpp
  src/frame.cpp
  src/tables.cpp
  src/http_gateway.cpp
  src/dispatcher.cpp
  src/domain.cpp
  src/catalog.cpp
  src/battle.cpp
  src/battle_replay.cpp
  src/fight_codec.cpp
  src/skill_engine.cpp
  src/repository.cpp
  src/world.cpp
  src/world_shared.cpp
  src/world_mail_misc.cpp
  src/world_view_other.cpp
  src/world_pet_raise.cpp
  src/world_karos_dragon.cpp
  src/world_home.cpp
  src/generated_handlers.cpp
)
target_include_directories(pkq_core PUBLIC include)
target_compile_options(pkq_core PRIVATE -Wall -Wextra -Wpedantic)
find_package(SQLite3 REQUIRED)
target_link_libraries(pkq_core PRIVATE SQLite3::SQLite3)

add_executable(pkq-server src/main.cpp)
target_link_libraries(pkq-server PRIVATE pkq_core)

enable_testing()
add_test(NAME frame_codec COMMAND pkq-server --self-test)
