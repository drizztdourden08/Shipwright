# Standalone build of the Archipelia option model checks. Not part of the game build: configure this folder alone.
#
#   cmake -S tests/yaml-golden -B build/yaml-golden [-DCMAKE_TOOLCHAIN_FILE=<vcpkg>/scripts/buildsystems/vcpkg.cmake]
#   cmake --build build/yaml-golden
#   node tests/yaml-golden/make-golden.mjs <client-kit dir>      # writes tests/yaml-golden/golden/*.yaml
#   ctest --test-dir build/yaml-golden --output-on-failure      # yaml-golden and rando-bridge (rando_check)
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
# The game side of the Randomizer tab bridge reads real CVars and cannot be built here; the pure map next to it can.
list(FILTER OPTION_SOURCES EXCLUDE REGEX "RandoSettingsBridge\\.cpp$")

# RandoSettingsMap.cpp (in Options/) uses the rule table of ApNames.cpp, whose header wants the game's
# randomizerTypes.h. The stub folder replaces it with the enums only and must come before the game's include folder.
set(APNAMES_SOURCE "${SOH_PROJECT_DIR}/soh/Network/Archipelia/Archipelago/ApNames.cpp")

foreach(target golden_check rando_check)
  add_executable(${target} ${target}.cpp ${OPTION_SOURCES} ${APNAMES_SOURCE})
  target_include_directories(${target} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/stub" "${SOH_PROJECT_DIR}")
  target_link_libraries(${target} PRIVATE nlohmann_json::nlohmann_json)
  if(MSVC)
    # The randomizer enum headers use __VA_OPT__, which needs the conforming preprocessor (as the game build sets).
    target_compile_options(${target} PRIVATE /utf-8 /W4 /Zc:preprocessor)
  else()
    target_compile_options(${target} PRIVATE -Wall -Wextra)
  endif()
endforeach()

enable_testing()
add_test(NAME yaml-golden
  COMMAND golden_check
    "${CMAKE_CURRENT_SOURCE_DIR}/schema"
    "${CMAKE_CURRENT_SOURCE_DIR}/fixtures"
    "${CMAKE_CURRENT_SOURCE_DIR}/golden")

# The Randomizer tab bridge: scenarios of Randomizer settings in rando/, against the shipped option files.
add_test(NAME rando-bridge
  COMMAND rando_check
    "${SOH_PROJECT_DIR}/soh/Network/Archipelia/data"
    "${CMAKE_CURRENT_SOURCE_DIR}/rando")
