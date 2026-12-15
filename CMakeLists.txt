cmake_minimum_required(VERSION 3.14)
project(https_server VERSION 1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Default to a Release build so benchmarks are meaningful.
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

find_package(OpenSSL REQUIRED)
find_package(Threads REQUIRED)

# Everything except main.cpp is a library, so the tests can link against it.
add_library(server_core STATIC
  src/config.cpp
  src/http_parser.cpp
  src/http_response.cpp
  src/logger.cpp
  src/router.cpp
  src/static_file_handler.cpp
  src/thread_pool.cpp
  src/tls.cpp
)
target_include_directories(server_core PUBLIC include)
target_link_libraries(server_core PUBLIC OpenSSL::SSL OpenSSL::Crypto Threads::Threads)
target_compile_options(server_core PUBLIC -Wall -Wextra)

add_executable(https_server src/main.cpp)
target_link_libraries(https_server PRIVATE server_core)

# Tests: ctest --test-dir build --output-on-failure
option(BUILD_TESTING "Build unit tests" ON)
if(BUILD_TESTING)
  enable_testing()
  foreach(name http_parser router thread_pool config static_file_handler)
    add_executable(${name}_test tests/${name}_test.cpp)
    target_link_libraries(${name}_test PRIVATE server_core)
    add_test(NAME ${name} COMMAND ${name}_test)
  endforeach()
endif()
