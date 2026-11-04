# Building the Archipelia fork on Windows

Prerequisites (checked 2026-11-03): Visual Studio 2022 Build Tools with MSVC v143 (14.44) and the Windows 10 SDK 10.0.26100,
CMake 4.4 on PATH, Python 3.11, git. Ninja is not needed. vcpkg is bootstrapped by the configure step into `build/x64/vcpkg`.

From the repository root:

```
cmake -S . -B build/x64 -G "Visual Studio 17 2022" -T v143 -A x64 -DCMAKE_BUILD_TYPE:STRING=Release
cmake --build build/x64 --config Release --target GenerateSohOtr
cmake --build build/x64 --config Release --parallel
```

First run: about 12 minutes to configure (vcpkg builds the dependencies), then about 8 minutes for the Release build.

Outputs:
- `x64/Release/soh.exe` (repository root, not `build/x64`)
- `build/x64/soh/soh.o2r` (copy it beside `soh.exe` to run)

Running needs `oot.o2r` extracted from the player's own ROM (or the ROM itself on first launch). Never commit ROMs or
ROM-derived archives.

## Test drivers (standalone, not part of the game build)

`tests/lobby` (lobby fixture driver) and `tests/yaml-golden` (YAML golden check) reuse the game build's vcpkg tree:

```
cmake -S tests/lobby -B build/tests-lobby -G "Visual Studio 17 2022" -A x64 ^
  -DCMAKE_TOOLCHAIN_FILE=%CD%/build/x64/vcpkg/scripts/buildsystems/vcpkg.cmake ^
  -DVCPKG_TARGET_TRIPLET=x64-windows-static -DVCPKG_MANIFEST_MODE=OFF ^
  -DVCPKG_INSTALLED_DIR=build/x64/vcpkg/installed ^
  -DCMAKE_PREFIX_PATH=build/x64/vcpkg/installed/x64-windows-static
cmake --build build/tests-lobby --config Release
```

The unattended end-to-end test (hidden desktop, no window on screen) is `tools/archipelia-test/e2e.mjs`; see its README.
