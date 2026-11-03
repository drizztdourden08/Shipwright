# Network stack for the two Archipelago clients (board item I-5)

Scope: pick the network stack for (a) the ported community Archipelago client (apclientpp) and (b) the new Archipelia lobby client (lobby protocol v1), both inside SoH 9.3.1 (branch `archipelia`).

Sources read: `community/Harkipellago` (jeromkiller/Shipwright_archipellago), `9.3.1`, `libultraship` at `da6daf1a` and `torch` at `2ab12fe9` (the gitlinks of this tree), `X:/archipelia/packages/lobby-protocol/README.md`, and the upstream READMEs/headers of apclientpp (`7f33a38`) and wswrap (`d0505e0`, files `wswrap.hpp` and `wswrap_websocketpp.hpp`) fetched read-only. Nothing was built or run.

## 0. Fork point, and a warning

`git merge-base 9.3.1 community/Harkipellago` = `b8a3998c51e04e141aaebfb6baf3aaccaade8368` ("Fix master sword timing info (#6552)", 2026-05-29).

- 9.3.1 is **523 commits** ahead of that point. The community tip is **337 commits** ahead of it (it also merged `develop`/`ackbar*` branches of upstream, so a part of its diff is upstream drift, not AP work).
- Every file reference below is a diff against that merge-base, not against 9.3.1. Several files moved or were reworked upstream since (see PORT-FOOTPRINT.md).

## 1. How the community branch brings in apclientpp and its dependencies

Command used: `git diff b8a3998c5 community/Harkipellago -- '*.cmake' '*CMakeLists.txt' vcpkg.json .gitmodules` (there is no `vcpkg.json`, neither on the branch nor in 9.3.1: Windows packages come from the `vcpkg_install_packages(...)` list in the root `CMakeLists.txt`).

| Concern | Community branch | Where | Ours (9.3.1) |
| --- | --- | --- | --- |
| apclientpp | `FetchContent`, `GIT_TAG 7f33a3849887983378258c2fe8fc3887f687c430`, `APCLIENTPP_BUILD_TESTING OFF`, header include dir only | `soh/CMakeLists.txt` l.329-336 | absent |
| wswrap | `FetchContent`, `GIT_TAG d0505e0ec53a26743f11051949a0dc66bcf44951`, include dir `${wswrap_SOURCE_DIR}/include` | l.321-327 | absent |
| websocketpp | `FetchContent_Declare` + `FetchContent_Populate`, commit `bce258674b2d544f981da4bf149244a76e8126c9` (comment: removed from vcpkg, microsoft/vcpkg#42678) | l.313-319 | absent |
| asio | `FetchContent`, `asio-1-30-2`, include dir `${asio_SOURCE_DIR}/asio/include`; global `add_compile_definitions(ASIO_STANDALONE)` | l.303-311, l.292 | absent |
| valijson | `FetchContent`, `v1.0.6`; also `valijson` added to the vcpkg list | l.295-301; root `CMakeLists.txt` l.90 | absent |
| JSON | nlohmann (already there via libultraship); `nlohmann-json` already in the vcpkg list | n/a | present |
| TLS | OpenSSL: `set(OPENSSL_USE_STATIC_LIBS ON)` (OFF on Fedora), `find_package(OpenSSL)` with `FATAL_ERROR` if missing; link `OpenSSL::SSL` and `OpenSSL::Crypto` on Windows and non-Windows; `openssl` added to the vcpkg list and to `macports-deps.txt` | l.365-381; l.734-735 and l.802-803 (link lists); root `CMakeLists.txt` l.90 | absent |
| CA store | `FetchContent` of `https://curl.se/ca/cacert.pem` (no hash, downloaded at configure time) into `<build>/networking`, `install(FILES ... DESTINATION ./networking COMPONENT ship)`; `Archipelago.cpp` l.79 loads `networking/cacert.pem` via `Ship::Context::LocateFileAcrossAppDirs` and passes it as 4th `APClient` argument | l.383-394 | absent |
| Submodules | `.gitmodules` adds `subprojects/wswrap` and `subprojects/apclientpp`, gitlinks `47438193...` and `a5b7b96b...` | `.gitmodules` | absent |
| Other | `include(FetchContent)` at top (l.2); MSVC `target_compile_options(... PUBLIC "/Zc:__cplusplus")` (l.500, needed by websocketpp/asio); SDL2_net and OpenSSL turned from "disable" into `FATAL_ERROR` ("todo: make archi optional") | l.2, l.500, l.354-381 | absent |
| CI | `libwebsocketpp-dev` in `apt-deps.txt`; `openssl +universal websocketpp +universal` in `macports-deps.txt`; a "Install valijson" step and a "Patch websocketpp" sed step (gcc/C++20 fix, zaphoyd/websocketpp#991) in `generate-builds.yml` | `.github/workflows/` | the dep lists moved to `linux-build-deps/*.txt` and `.github/macports.yml` |

Observations that matter for the port:

1. **The submodules are dead weight.** Nothing in CMake references `subprojects/`. The build uses `FetchContent` only, at pins that differ from the gitlinks (apclientpp `7f33a38` vs `a5b7b96`, wswrap `d0505e0` vs `4743819`). Drop the submodules, keep the `FetchContent` pins.
2. **System websocketpp (apt, macports) is redundant** with the pinned `FetchContent` copy, and the CI sed patch edits a header that the build does not include first. Drop `libwebsocketpp-dev` / `websocketpp` and the sed step, or the patch has to be applied to the fetched copy.
3. **Everything is wrapped in `if(BUILD_REMOTE_CONTROL)`.** 9.3.1 removed that flag (commit `f3413bfd2` "Remove REMOTE_CONTROL flags while building (#6732)"; `git grep BUILD_REMOTE_CONTROL 9.3.1` only hits CI command lines). The block must be ported **unconditionally**, or it is dead code. Same for the `ENABLE_REMOTE_CONTROL` `#ifdef`s (community: `Network.h`, `Network.cpp`, `OTRGlobals.cpp`, `Anchor/Menu.cpp`, `SohMenuNetwork.cpp`), which 9.3.1 no longer has.
4. **valijson is optional.** apclientpp: "valijson, schema validation, optional, define `AP_NO_SCHEMA` to drop it". `Archipelago.cpp` never includes valijson. Define `AP_NO_SCHEMA` and drop valijson (one less FetchContent, one less vcpkg package, no CI install step).
5. `FetchContent_Populate(websocketpp)` triggers CMP0169 deprecation on CMake 3.30+; use `FetchContent_Declare(... SOURCE_SUBDIR does-not-exist)` + `MakeAvailable`, or `DOWNLOAD_ONLY`-style, when porting.
6. The cert-store download has no hash and breaks offline configures. Pin a copy in the repo (with the curl licence note) or hash it with `URL_HASH`.
7. apclientpp transport facts (README at the pinned commit): header-only; nlohmann json required; websocketpp + standalone asio on desktop; OpenSSL for `wss` (needs `crypt32` on Windows; CMake's `FindOpenSSL` adds it for static OpenSSL); C++14 or newer; a URI with no scheme tries `wss://` then `ws://`; `poll()` must be pumped by the caller. The community client pumps it from `OnGameFrameUpdate` (`Archipelago.cpp` l.1703), so **the AP socket is only serviced while a game frame runs**.

## 2. What 9.3.1 already ships

Checked in `soh/`, `libultraship/` and `torch/` at the gitlinks of this tree, plus the vcpkg list.

| Need | Present? | Where / note |
| --- | --- | --- |
| nlohmann json | **yes** | `libultraship/src/CMakeLists.txt` l.95-96: `find_package(nlohmann_json REQUIRED)` + `target_link_libraries(libultraship PUBLIC nlohmann_json::nlohmann_json)`, so `soh` gets it transitively; used in 43 files under `soh/soh`. Windows: `nlohmann-json` in the vcpkg list (root `CMakeLists.txt` l.106). Linux: `nlohmann-json3-dev` in `linux-build-deps/apt.txt`. |
| SHA-256 | **no** | None in `soh/`, `libultraship/`, `torch/`. LUS `Archive.cpp` documents "SHA-256" in `Archive.h` l.44 but computes **BLAKE2b** (`crypto_blake2b_*` from Monocypher, `Archive.cpp` l.242-254). Monocypher is built with its optional `monocypher-ed25519.c` (which brings SHA-512, not SHA-256). `torch/lib/TinySHA1.hpp` and StormLib's libtomcrypt are SHA-1. `soh/soh/Extractor` has CRC32C only. |
| base64 | **no** | Only StormLib's libtomcrypt `base64_decode.c` inside `torch/lib` (decode only, a private part of a third-party library, not an API we can call). |
| yaml-cpp | **yes, indirectly** | `torch/CMakeLists.txt` l.339-347: `FetchContent` `yaml-cpp-0.9.0`, linked `PRIVATE` to `torch`; `torch` publishes `${yaml-cpp_SOURCE_DIR}/include` as PUBLIC (l.442) and the root `CMakeLists.txt` sets `YAML_CPP_STATIC_DEFINE` on `torch`. `soh` links `torch` but **no file under `soh/soh` includes a yaml header today**. Usable, but it is a transitive accident: link `yaml-cpp` explicitly if we ever depend on it. |
| OpenSSL | no | Not in 9.3.1. Comes with the AP port (above). |
| asio / websocketpp | no | Come with the AP port. |
| libcurl | no | Not present. |

## 3. Lobby protocol facts that drive the choice

From the protocol README: WebSocket on one port (`38290`) that serves both `ws://` and `wss://` (server sniffs the first byte); path `/archipelia/lobby`; text frames only, JSON, 1 MiB limit after `welcome`, 64 KiB before; chunks of 262144 raw bytes sent as base64 in `upload.chunk`, so about 350 KB per frame; client "SHOULD try `wss://` first and fall back to `ws://` only when the TLS handshake fails, never after a certificate error on a host that offered TLS with a valid certificate before"; server pings every 30 s; `lobby.started.room.tls` is `yes|no|auto`; the desktop pins the SHA-256 of the server certificate for admin, which tells us standalone servers commonly run **self-signed** certificates. Hashes are SHA-256 lowercase hex; a YAML needs only its bytes hashed (the server parses it), so **the client needs no YAML parser**.

What wswrap (the websocket layer under apclientpp) offers, read from `wswrap_websocketpp.hpp` at the pinned commit:

- Constructor `WS(uri, onopen, onclose, onmessage, onerror = nullptr, cert_store = "")`. No custom headers, no SSL context, no verify callback.
- TLS: `verify_peer` against a CA file (`load_verify_file`) or the system store (Windows: the "ROOT" store pushed into the `SSL_CTX`). Verification is **switched off for `localhost`, `127.0.0.1`, `::1`**. No pinning, no trust-on-first-use, no accept-self-signed switch.
- No `set_tlsext_host_name` (no SNI) and no hostname check call in that file.
- Error callback gives a message string: a failed handshake and a rejected certificate are not distinguishable without string matching.
- No `max_message_size` set (websocketpp default applies), single-threaded: `poll()`/`run()` and the destructor must be on one thread.

## 4. Recommendation

**Use one shared dependency set, and one websocket implementation per need:**

1. Port the community block unconditionally (no `BUILD_REMOTE_CONTROL`), keeping exactly these deps: standalone **asio 1.30.2**, **websocketpp `bce2586`**, **OpenSSL** (find_package, static on Windows/macOS/Linux as the community does), **wswrap `d0505e0`** and **apclientpp `7f33a38`** with `AP_NO_SCHEMA`. Drop valijson, the two submodules, system websocketpp, and the unpinned cacert download (or pin it).
2. **apclientpp keeps wswrap** (it owns it and expects it), pumped from the game frame as the community does. Archipelago rooms are CA-signed (archipelago.gg) or plain `ws://`, which is what wswrap handles.
3. **The lobby client does not use wswrap. It uses websocketpp + asio + OpenSSL directly**, in a small `LobbyTransport` class (about 250 lines): TLS first on `38290`, then plain `ws://` fallback, own `SSL_CTX` with a verify callback that implements (a) normal CA verification, (b) pin of the SHA-256 certificate fingerprint for self-signed LAN servers (trust on first use, stored with the lobby profile), (c) a distinct "TLS handshake failed" vs "certificate rejected" outcome so the protocol's fallback rule is implementable, SNI set for hostnames, `max_message_size` raised to 2 MiB. It runs its own `asio::io_context` thread and hands decoded JSON to the game/UI thread through a mutex-guarded queue, because the lobby is used from menus and from the file-select screen, where `OnGameFrameUpdate` (the AP pump) does not run.
4. **sha256 and base64 come from OpenSSL's libcrypto**, already linked for TLS: `EVP_Digest*` (SHA-256, streamed in 256 KiB blocks for a 64 MiB world) and `EVP_EncodeBlock` / `EVP_DecodeBlock` (standard alphabet with padding; each chunk is encoded independently, so the 262144-byte chunk size poses no alignment issue; strip padding bytes from `EVP_DecodeBlock`'s length for `file.chunk`). No new dependency, no hand-rolled crypto.
5. **json = nlohmann** (already there). **yaml = nothing**: hash the file bytes, send `size` and `sha256`; read `name` and `game` for the `slots[]` entries with a tiny line scanner or, if ever needed, link `yaml-cpp` explicitly (it exists via torch at 0.9.0).
6. Room hand-off: map `lobby.started.room.tls` to the URI given to `APClient`: `yes` -> `wss://host:port`, `no` -> `ws://host:port`, `auto` -> bare `host:port` (apclientpp tries `wss` then `ws` itself). On loopback, use `room.localAddress`, which wswrap accepts without certificate checks.

### Why this and not the alternatives

- **Reuse wswrap for the lobby too** (least code): rejected because it cannot express the protocol's TLS rules. No pinning or self-signed acceptance (the likely real-world case for a standalone host), verification silently off on loopback, no SNI, and a handshake failure cannot be told from a certificate failure, which the fallback rule requires. A string match on error text would be brittle. If schedule forces a stopgap, wswrap with plain `ws://` on loopback/LAN works with no extra code, but it should not ship as the TLS story.
- **A second websocket library** (libcurl WebSockets, IXWebSocket, Boost.Beast): rejected. It adds a dependency tree and a second OpenSSL consumer while websocketpp, asio and OpenSSL must be built for apclientpp anyway. Both clients then share one pinned asio, one websocketpp and one OpenSSL, which avoids ODR and version-pair problems (the apclientpp README warns that "some websocketpp and asio versions are incompatible").
- **TLS off (`WSWRAP_NO_SSL`)**: rejected. Archipelago rooms on archipelago.gg need `wss`, and the lobby protocol tells clients to try TLS first.
- **Hand-rolled SHA-256/base64**: rejected, OpenSSL is already a hard dependency and is audited.

### Open points for I-8 / the lobby client task

- Build-time cost: asio + websocketpp + OpenSSL are header-only/pre-built; expect small compile-time growth in the TUs that include `apclient.hpp` only. Keep `apclient.hpp` out of widely included headers (the community `SeedContext.h` includes `Archipelago.h`, which pulls `nlohmann` but not `apclient.hpp`; keep it that way).
- Windows static OpenSSL via vcpkg triplet `x64-windows-static` (arm64: `arm64-windows-static`) must build `openssl` on first configure; this lengthens a cold CI run.
- Linux: OpenSSL dev package (`libssl-dev`, `openssl-devel`, `openssl`) must be added to `linux-build-deps/{apt,dnf,pacman,zypper}.txt` and `flake.nix`; the macOS port needs `openssl +universal` in `.github/macports.yml`.
- Decide where the CA bundle for CA-signed lobby hosts comes from: the same pinned `cacert.pem` the AP client uses.
