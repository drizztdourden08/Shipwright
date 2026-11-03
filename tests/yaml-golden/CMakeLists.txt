# Standalone build of the Archipelia option model checks. Not part of the game build: configure this folder alone.
#
#   cmake -S tests/yaml-golden -B build/yaml-golden [-DCMAKE_TOOLCHAIN_FILE=<vcpkg>/scripts/buildsystems/vcpkg.cmake]
#   cmake --build build/yaml-golden
#   node tests/yaml-golden/make-golden.mjs <client-kit dir>      # writes tests/yaml-golden/golden/*.yaml
#   ctest --test-dir build/yaml-golden --output-on-failure
#
# Needs nlohmann_json (SoH already gets it from vcpkg) and a C++20 compiler. Uses no other SoH or libultraship code.
cmake_minimum_required(VERSION 3.20)
project(archipelia_yaml_golden CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(nlohmann_json CONFIG REQUIRED)

# The sources include each other as "soh/Network/Archipelia/Options/...", relative to the soh/ project folder.
set(SOH_PROJECT_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../soh" CACHE PATH "The soh/ folder of the repository")
file(GLOB OPTION_SOURCES CONFIGURE_DEPENDS "${SOH_PROJECT_DIR}/soh/Network/Archipelia/Options/*.cpp")

add_executable(golden_check golden_check.cpp ${OPTION_SOURCES})
target_include_directories(golden_check PRIVATE "${SOH_PROJECT_DIR}")
target_link_libraries(golden_check PRIVATE nlohmann_json::nlohmann_json)
if(MSVC)
  target_compile_options(golden_check PRIVATE /utf-8 /W4)
else()
  target_compile_options(golden_check PRIVATE -Wall -Wextra)
endif()

enable_testing()
add_test(NAME yaml-golden
  COMMAND golden_check
    "${CMAKE_CURRENT_SOURCE_DIR}/schema"
    "${CMAKE_CURRENT_SOURCE_DIR}/fixtures"
    "${CMAKE_CURRENT_SOURCE_DIR}/golden")
