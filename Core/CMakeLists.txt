cmake_minimum_required(VERSION 3.16)
project(AtlasScapeCore VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release)
endif()

find_package(Threads REQUIRED)

add_library(atlasscape_core STATIC
  src/geo.cpp
  src/raster.cpp
  src/antenna.cpp
  src/propagation.cpp
  src/coverage.cpp
  src/drive.cpp
  src/los.cpp
  src/image.cpp
)
target_include_directories(atlasscape_core PUBLIC include)
target_link_libraries(atlasscape_core PUBLIC Threads::Threads)
if(MSVC)
  target_compile_options(atlasscape_core PRIVATE /W4 /permissive-)
  target_compile_definitions(atlasscape_core PUBLIC _USE_MATH_DEFINES NOMINMAX)
else()
  target_compile_options(atlasscape_core PRIVATE -Wall -Wextra)
endif()

add_executable(atlasscape tools/atlasscape_cli.cpp)
target_link_libraries(atlasscape PRIVATE atlasscape_core)

enable_testing()
add_executable(atlasscape_tests tests/test_core.cpp)
target_link_libraries(atlasscape_tests PRIVATE atlasscape_core)
add_test(NAME core COMMAND atlasscape_tests WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR})
