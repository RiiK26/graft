> **Usage:** Build reference for compiling `graft` on Linux host, generating `compile_commands.json` for `clangd`, cross-compiling `libgraft.so` with Android NDK, and running CI checks.

# Building & Cross-Compiling

## Linux Host

Requires CMake 3.18+, Ninja, a C99 compiler (`gcc` or `clang`), and system `x11`, `egl`, and `glesv2` dev headers for the preview binary.

```bash
# Configure, build, and run unit tests
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug -DGRAFT_BUILD_TESTS=ON -DGRAFT_BUILD_PREVIEW=ON
cmake --build build && ctest --test-dir build --output-on-failure

# Launch the phone-sized live overlay preview (no SDL/GLFW)
./build/preview_egl_x11 [optional/path/to/font.ttf]
```

Preview controls:
- Click the floating `graft` logo bubble to **show / hide** the menu, drag to either bezel to snap, push past an edge to tuck immediately, or leave idle for `1.8s` to auto-tuck.
- Drag the panel title bar to reposition the overlay (clamped to safe-area insets).
- Switch between **Dark** and **Light** mode under the **Config** tab.

### ASan + UBSan Check

```bash
cmake -B build-asan -G Ninja \
  -DCMAKE_BUILD_TYPE=Debug \
  -DCMAKE_C_FLAGS="-fsanitize=address,undefined -fno-omit-frame-pointer" \
  -DCMAKE_EXE_LINKER_FLAGS="-fsanitize=address,undefined" \
  -DGRAFT_BUILD_TESTS=ON -DGRAFT_BUILD_PREVIEW=ON
cmake --build build-asan && ctest --test-dir build-asan --output-on-failure
rm -rf build-asan
```

### IDE Setup (`clangd`)

CMake enables `CMAKE_EXPORT_COMPILE_COMMANDS ON` automatically and writes `build/compile_commands.json` (git-ignored). [.clangd](../.clangd) points at it with strict C99 flags and sets `UnusedIncludes: None` to prevent false-positive hints on `graft.h` and `gf_internal.h`.

---

## Android NDK Cross-Compile

Tested with **Android NDK r30** (`$NDK_HOME=/opt/android-ndk`, `android-21`+). Supported ABIs: `arm64-v8a`, `armeabi-v7a`, `x86`, `x86_64` (portable C99 for `riscv64`).

```bash
cmake -B build-android-arm64-v8a -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE="$NDK_HOME/build/cmake/android.toolchain.cmake" \
  -DANDROID_ABI=arm64-v8a \
  -DANDROID_PLATFORM=android-21 \
  -DCMAKE_BUILD_TYPE=Release \
  -DGRAFT_SHARED=ON \
  -DGRAFT_BUILD_TESTS=OFF \
  -DGRAFT_BUILD_PREVIEW=OFF
cmake --build build-android-arm64-v8a
```

Pass `-DGRAFT_GLES2=ON` for OpenGL ES 2.0 fallback targets. Android flags live in [resources/cmake/android.cmake](../resources/cmake/android.cmake) (`-Oz`, `-ffunction-sections -fdata-sections`, `--gc-sections`, `--exclude-libs,ALL`, `-z noexecstack`, 16 KB page alignment `-z max-page-size=16384`).

Verified stripped shared library sizes (NDK r30, Release, `GRAFT_SHARED=ON`):

| Target | Size | Linked Libraries (`DT_NEEDED`) |
| :--- | :--- | :--- |
| `arm64-v8a` (GLES3) | ~60 KB | `libm.so`, `libGLESv3.so`, `libdl.so`, `libc.so` |
| `armeabi-v7a` (GLES3) | ~50 KB *(v0)* | `libm.so`, `libGLESv3.so`, `libdl.so`, `libc.so` |
| `armeabi-v7a` (GLES2) | ~50 KB *(v0)* | `libm.so`, `libGLESv2.so`, `libdl.so`, `libc.so` |
| `x86_64` (GLES3) | ~61 KB *(v0)* | `libm.so`, `libGLESv3.so`, `libdl.so`, `libc.so` |
| `x86` (GLES3) | ~66 KB *(v0)* | `libm.so`, `libGLESv3.so`, `libdl.so`, `libc.so` |

---

## CMake Options

| Option | Default | Description |
| :--- | :--- | :--- |
| `GRAFT_SHARED` | `OFF` | Build `libgraft.so` exporting only `GF_API` symbols. |
| `GRAFT_BUILD_GLES3` | `ON` | Build the OpenGL ES renderer backend. |
| `GRAFT_GLES2` | `OFF` | Compile the backend in GLES 2.0 compatibility mode. |
| `GRAFT_BUILD_TESTS` | `ON` (host) | Build the zero-dependency C99 unit test runner (`graft_tests`). |
| `GRAFT_BUILD_PREVIEW` | `ON` (host) | Build the Linux X11/EGL/GLES3 live preview (`preview_egl_x11`). |

When cross-compiling (`CMAKE_CROSSCOMPILING`), tests and preview default to `OFF`.

---

## CI & Security Workflows

- [`.github/workflows/ci.yml`](../.github/workflows/ci.yml) — runs host `ASan` + `UBSan` + `ctest`, Clang `libgraft.so` symbol/size check, and the 5-target Android NDK matrix (`arm64-v8a`, `armeabi-v7a` GLES3 & GLES2, `x86`, `x86_64`).
- [`.github/workflows/codeql.yml`](../.github/workflows/codeql.yml) — runs GitHub CodeQL (`c-cpp`, `security-extended`) over the host CMake build on pushes/PRs to `main` and weekly via cron.

