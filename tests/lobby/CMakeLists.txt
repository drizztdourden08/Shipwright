# Standalone build of the lobby client's state machine checks. Not part of the game build: configure this folder alone.
#
#   cmake -S tests/lobby -B build/lobby [-DCMAKE_TOOLCHAIN_FILE=<vcpkg>/scripts/buildsystems/vcpkg.cmake]
#   cmake --build build/lobby
#   ctest --test-dir build/lobby --output-on-failure
#   (or run build/lobby/lobby_session_test <X:/archipelia/packages/lobby-protocol/fixtures> directly)
#
# Needs nlohmann_json and a C++20 compiler. Links only the pure lobby files (beacon record, messages, parser, session): no OpenSSL,
# websocketpp, asio or game code.
cmake_minimum_required(VERSION 3.20)
project(archipelia_lobby_session_test CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(nlohmann_json CONFIG REQUIRED)

# The sources include each other relative to the soh/ project folder: "soh/Network/Archipelia/Lobby/...".
set(SOH_PROJECT_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../soh" CACHE PATH "The soh/ folder of the repository")
set(LOBBY_FIXTURES_DIR "X:/archipelia/packages/lobby-protocol/fixtures" CACHE PATH
    "fixtures/ of the lobby-protocol package")
set(LOBBY_DIR "${SOH_PROJECT_DIR}/soh/Network/Archipelia/Lobby")

add_executable(lobby_session_test
  lobby_session_test.cpp
  "${LOBBY_DIR}/LobbyBeacon.cpp"
  "${LOBBY_DIR}/LobbyMessages.cpp"
  "${LOBBY_DIR}/LobbyParse.cpp"
  "${LOBBY_DIR}/LobbySession.cpp"
  "${LOBBY_DIR}/LobbySessionMessages.cpp"
  "${LOBBY_DIR}/LobbySessionUploads.cpp")
target_include_directories(lobby_session_test PRIVATE "${SOH_PROJECT_DIR}")
target_link_libraries(lobby_session_test PRIVATE nlohmann_json::nlohmann_json)
if(MSVC)
  target_compile_options(lobby_session_test PRIVATE /utf-8 /W4)
else()
  target_compile_options(lobby_session_test PRIVATE -Wall -Wextra)
endif()

enable_testing()
add_test(NAME lobby-session COMMAND lobby_session_test "${LOBBY_FIXTURES_DIR}")
