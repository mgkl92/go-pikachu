cmake_minimum_required(VERSION 3.24)

project(mgkl_pkqgo_server VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(PKQGO_BUILD_TESTS "Build unit tests" ON)
option(PKQGO_ENABLE_SANITIZERS "Build with ASan and UBSan" OFF)

add_library(pkqgo_project_options INTERFACE)

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
  target_compile_options(pkqgo_project_options INTERFACE
    -Wall
    -Wextra
    -Wpedantic
    -Wshadow
    -Wnon-virtual-dtor
    -Woverloaded-virtual
    -Wno-unused-parameter
  )
endif()

if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
  target_compile_definitions(pkqgo_project_options INTERFACE
    $<$<CONFIG:Debug>:_GLIBCXX_ASSERTIONS>
  )
endif()

if(PKQGO_ENABLE_SANITIZERS)
  if(NOT CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    message(FATAL_ERROR "PKQGO_ENABLE_SANITIZERS requires GCC or Clang")
  endif()
  target_compile_options(pkqgo_project_options INTERFACE
    -fsanitize=address,undefined
    -fno-omit-frame-pointer
  )
  target_link_options(pkqgo_project_options INTERFACE
    -fsanitize=address,undefined
  )
endif()

add_library(pkqgo_server_app STATIC
  src/cli.cc
  src/wire/byte_reader.cc
  src/wire/byte_writer.cc
  src/wire/frame.cc
)
target_include_directories(pkqgo_server_app PUBLIC src)
target_link_libraries(pkqgo_server_app PUBLIC pkqgo_project_options)
target_compile_definitions(pkqgo_server_app PUBLIC
  PKQGO_SERVER_VERSION="${PROJECT_VERSION}"
)

add_executable(pkqgo-server src/main.cc)
target_link_libraries(pkqgo-server PRIVATE pkqgo_server_app)

if(PKQGO_BUILD_TESTS)
  include(FetchContent)

  set(BUILD_GMOCK OFF CACHE BOOL "" FORCE)
  set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
  FetchContent_Declare(
    googletest
    URL https://github.com/google/googletest/archive/refs/tags/v1.14.0.tar.gz
    URL_HASH SHA256=8ad598c73ad796e0d8280b082cebd82a630d73e73cd3c70057938a6501bba5d7
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
  )
  FetchContent_MakeAvailable(googletest)

  enable_testing()
  include(GoogleTest)

  add_executable(pkqgo_cli_test tests/unit/cli_test.cc)
  target_link_libraries(pkqgo_cli_test PRIVATE pkqgo_server_app GTest::gtest_main)
  gtest_discover_tests(pkqgo_cli_test)

  add_executable(pkqgo_result_test tests/unit/result_test.cc)
  target_link_libraries(
    pkqgo_result_test
    PRIVATE pkqgo_server_app GTest::gtest_main
  )
  gtest_discover_tests(pkqgo_result_test)

  add_executable(pkqgo_byte_reader_test tests/unit/byte_reader_test.cc)
  target_link_libraries(
    pkqgo_byte_reader_test
    PRIVATE pkqgo_server_app GTest::gtest_main
  )
  gtest_discover_tests(pkqgo_byte_reader_test)

  add_executable(pkqgo_byte_writer_test tests/unit/byte_writer_test.cc)
  target_link_libraries(
    pkqgo_byte_writer_test
    PRIVATE pkqgo_server_app GTest::gtest_main
  )
  gtest_discover_tests(pkqgo_byte_writer_test)

  add_executable(pkqgo_frame_test tests/unit/frame_test.cc)
  target_link_libraries(
    pkqgo_frame_test
    PRIVATE pkqgo_server_app GTest::gtest_main
  )
  gtest_discover_tests(pkqgo_frame_test)

  add_executable(pkqgo_wire_vectors_test tests/unit/wire_vectors_test.cc)
  target_link_libraries(
    pkqgo_wire_vectors_test
    PRIVATE pkqgo_server_app GTest::gtest_main
  )
  set(PKQGO_WIRE_VECTORS_FILE
    "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/wire_vectors.json")
  target_compile_definitions(pkqgo_wire_vectors_test PRIVATE
    PKQGO_WIRE_VECTORS_PATH="${PKQGO_WIRE_VECTORS_FILE}")
  gtest_discover_tests(pkqgo_wire_vectors_test)
endif()
