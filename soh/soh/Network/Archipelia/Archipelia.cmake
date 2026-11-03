# Archipelia: dependencies of the Archipelago client (apclientpp, wswrap, websocketpp, standalone asio, OpenSSL).
#
# Included from soh/CMakeLists.txt once the target (${PROJECT_NAME}) is defined and linked. See
# docs/archipelia/TRANSPORT.md for the choices. Summary:
#   - the four header-only libraries are fetched at pinned commit SHAs; SOURCE_SUBDIR points to a directory that does
#     not exist, so FetchContent_MakeAvailable only downloads (no add_subdirectory, no CMP0169 warning, no test targets)
#   - AP_NO_SCHEMA drops apclientpp's valijson dependency, ASIO_STANDALONE drops boost
#   - OpenSSL (static when the platform has static libraries) is needed for wss://. On Windows it comes from vcpkg
#     (root CMakeLists.txt, triplet x64-windows-static). zlib is needed by websocketpp's permessage-deflate.
#   - networking/cacert.pem (Mozilla CA bundle, see networking/cacert.NOTICE.txt) is installed next to the game; the
#     client passes it to wswrap as the CA store.

include(FetchContent)

FetchContent_Declare(
    asio
    GIT_REPOSITORY https://github.com/chriskohlhoff/asio.git
    GIT_TAG 12e0ce9e0500bf0f247dbd1ae894272656456079 # asio-1-30-2
    SOURCE_SUBDIR archipelia-header-only
)
# websocketpp was removed from vcpkg (microsoft/vcpkg#42678), so it is fetched. This commit already has the C++20
# constructor fixes of zaphoyd/websocketpp#991, no patch step is needed.
FetchContent_Declare(
    websocketpp
    GIT_REPOSITORY https://github.com/zaphoyd/websocketpp.git
    GIT_TAG bce258674b2d544f981da4bf149244a76e8126c9
    SOURCE_SUBDIR archipelia-header-only
)
FetchContent_Declare(
    wswrap
    GIT_REPOSITORY https://github.com/black-sliver/wswrap.git
    GIT_TAG d0505e0ec53a26743f11051949a0dc66bcf44951
    SOURCE_SUBDIR archipelia-header-only
)
FetchContent_Declare(
    apclientpp
    GIT_REPOSITORY https://github.com/black-sliver/apclientpp.git
    GIT_TAG 7f33a3849887983378258c2fe8fc3887f687c430
    SOURCE_SUBDIR archipelia-header-only
)
FetchContent_MakeAvailable(asio websocketpp wswrap apclientpp)

target_include_directories(${PROJECT_NAME} SYSTEM PRIVATE
    ${asio_SOURCE_DIR}/asio/include
    ${websocketpp_SOURCE_DIR}
    ${wswrap_SOURCE_DIR}/include
    ${apclientpp_SOURCE_DIR}
)
target_compile_definitions(${PROJECT_NAME} PRIVATE ASIO_STANDALONE AP_NO_SCHEMA)

if(MSVC)
    # websocketpp and asio test __cplusplus, which MSVC reports as 199711L unless this is set
    target_compile_options(${PROJECT_NAME} PRIVATE /Zc:__cplusplus)
endif()

# TLS. Prefer static libraries, fall back to shared ones (Fedora ships no libssl.a).
set(OPENSSL_USE_STATIC_LIBS ON)
find_package(OpenSSL QUIET)
if(NOT OPENSSL_FOUND)
    set(OPENSSL_USE_STATIC_LIBS OFF)
    find_package(OpenSSL REQUIRED)
endif()
find_package(ZLIB REQUIRED)
target_link_libraries(${PROJECT_NAME} PRIVATE OpenSSL::SSL OpenSSL::Crypto ZLIB::ZLIB)
if(WIN32)
    target_link_libraries(${PROJECT_NAME} PRIVATE crypt32 ws2_32)
endif()

# CA bundle, loaded by ApClient from networking/cacert.pem in the app directories.
set(ARCHIPELIA_CACERT ${CMAKE_CURRENT_LIST_DIR}/networking/cacert.pem)
if(CMAKE_SYSTEM_NAME STREQUAL "Darwin")
    install(FILES ${ARCHIPELIA_CACERT} DESTINATION ../Resources/networking COMPONENT ship)
elseif(NOT CMAKE_SYSTEM_NAME MATCHES "NintendoSwitch|CafeOS")
    install(FILES ${ARCHIPELIA_CACERT} DESTINATION ./networking COMPONENT ship)
    # development builds run from the build output directory
    add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory $<TARGET_FILE_DIR:${PROJECT_NAME}>/networking
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${ARCHIPELIA_CACERT}
                $<TARGET_FILE_DIR:${PROJECT_NAME}>/networking/cacert.pem
    )
endif()

# Option schema of the oot_soh apworld (exported by tools/apworld/export-schema.py), read by the Options page from
# archipelia/ next to the game.
set(ARCHIPELIA_SCHEMA
    ${CMAKE_CURRENT_LIST_DIR}/data/options.json
    ${CMAKE_CURRENT_LIST_DIR}/data/options.meta.json
)
# Licence texts of the fetched libraries, shipped under archipelia/licenses/<library>/.
set(ARCHIPELIA_LICENSE_DIRS asio websocketpp wswrap apclientpp)
if(NOT CMAKE_SYSTEM_NAME MATCHES "NintendoSwitch|CafeOS")
    if(CMAKE_SYSTEM_NAME STREQUAL "Darwin")
        set(ARCHIPELIA_DATA_DEST ../Resources/archipelia)
    else()
        set(ARCHIPELIA_DATA_DEST ./archipelia)
    endif()
    install(FILES ${ARCHIPELIA_SCHEMA} DESTINATION ${ARCHIPELIA_DATA_DEST} COMPONENT ship)
    foreach(lib ${ARCHIPELIA_LICENSE_DIRS})
        file(GLOB lib_licenses LIST_DIRECTORIES false
             ${${lib}_SOURCE_DIR}/LICENSE* ${${lib}_SOURCE_DIR}/COPYING* ${${lib}_SOURCE_DIR}/asio/LICENSE*)
        install(FILES ${lib_licenses} DESTINATION ${ARCHIPELIA_DATA_DEST}/licenses/${lib} COMPONENT ship)
    endforeach()
    add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory $<TARGET_FILE_DIR:${PROJECT_NAME}>/archipelia
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${ARCHIPELIA_SCHEMA} $<TARGET_FILE_DIR:${PROJECT_NAME}>/archipelia
    )

    # oot_soh.apworld (built from the pinned community source by tools/apworld/build-apworld.mjs) and its Sigstore
    # bundle oot_soh.apworld.sigstore.json (written by the release workflow's attestation step). The client sends both
    # to a lobby in `hello`, see tools/apworld/README.md. They are optional: each file is installed and copied only
    # when it exists in ARCHIPELIA_APWORLD_DIR as CMake configures, so a build without them still works (re-run CMake
    # after building the apworld). oot_soh.apworld.json is the builds manifest of the Archipelia client-kit (the same
    # script writes it); it ships beside the apworld.
    set(ARCHIPELIA_APWORLD_DIR ${CMAKE_SOURCE_DIR}/build/archipelia-apworld CACHE PATH
        "Folder with oot_soh.apworld, oot_soh.apworld.json and oot_soh.apworld.sigstore.json, installed into archipelia/ when present")
    # Every file the script wrote: the plain and the per-AP-version apworld names the manifest lists, the manifest and
    # any Sigstore bundles.
    file(GLOB ARCHIPELIA_APWORLD_FILES LIST_DIRECTORIES false
         ${ARCHIPELIA_APWORLD_DIR}/oot_soh*.apworld ${ARCHIPELIA_APWORLD_DIR}/oot_soh*.apworld.json
         ${ARCHIPELIA_APWORLD_DIR}/oot_soh*.apworld.sigstore.json)
    if(NOT ARCHIPELIA_APWORLD_FILES)
        message(STATUS "Archipelia: no apworld files in ${ARCHIPELIA_APWORLD_DIR}, none installed")
    endif()
    if(ARCHIPELIA_APWORLD_FILES)
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${ARCHIPELIA_APWORLD_FILES})
        install(FILES ${ARCHIPELIA_APWORLD_FILES} DESTINATION ${ARCHIPELIA_DATA_DEST} COMPONENT ship)
        add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different ${ARCHIPELIA_APWORLD_FILES} $<TARGET_FILE_DIR:${PROJECT_NAME}>/archipelia
        )
    endif()
endif()
