# graft — zero-dependency, pure C99 immediate-mode floating overlay GUI library.
#
# Host configure, build, and test:
#   cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug -DGRAFT_BUILD_TESTS=ON -DGRAFT_BUILD_PREVIEW=ON
#   cmake --build build && ctest --test-dir build --output-on-failure
#
# Android NDK shared library (ABIs: arm64-v8a, armeabi-v7a, x86, x86_64):
#   cmake -B build-android-arm64-v8a -G Ninja \
#     -DCMAKE_TOOLCHAIN_FILE="$NDK_HOME/build/cmake/android.toolchain.cmake" \
#     -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-21 \
#     -DCMAKE_BUILD_TYPE=Release -DGRAFT_SHARED=ON
#   cmake --build build-android-arm64-v8a
#
# Key options:
#   GRAFT_SHARED=ON        Build libgraft.so exporting only GF_API symbols.
#   GRAFT_BUILD_GLES3=ON   Build the OpenGL ES renderer backend (ON by default).
#   GRAFT_GLES2=ON         Compile the backend in GLES 2.0 compatibility mode.
#   GRAFT_BUILD_TESTS=ON   Build the zero-dependency C99 unit test runner.
#   GRAFT_BUILD_PREVIEW=ON Build the Linux X11/EGL/GLES3 live preview binary.

cmake_minimum_required(VERSION 3.18)

project(graft VERSION 0.1.0 LANGUAGES C)

set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(GRAFT_SHARED "Build graft as a shared library exporting only GF_API symbols" OFF)
option(GRAFT_BUILD_GLES3 "Build the OpenGL ES renderer backend" ON)
option(GRAFT_GLES2 "Compile the OpenGL ES backend in GLES 2.0 compatibility mode" OFF)

if(CMAKE_CROSSCOMPILING)
  set(_graft_default_host_tools OFF)
else()
  set(_graft_default_host_tools ON)
endif()

option(GRAFT_BUILD_TESTS "Build the zero-dependency C99 unit tests" ${_graft_default_host_tools})
option(GRAFT_BUILD_PREVIEW "Build the standalone Linux X11/EGL/GLES preview" ${_graft_default_host_tools})

if(ANDROID)
  include("${CMAKE_CURRENT_SOURCE_DIR}/resources/cmake/android.cmake")
endif()

set(GRAFT_CORE_SOURCES
  src/core/gf_arena.c
  src/core/gf_hash.c
  src/core/gf_draw.c
  src/font/gf_ttf.c
  src/font/gf_atlas.c
  src/ui/gf_theme.c
  src/ui/gf_context.c
  src/ui/gf_layout.c
  src/ui/gf_widgets.c
)

set(GRAFT_BACKEND_SOURCES)
if(GRAFT_BUILD_GLES3)
  list(APPEND GRAFT_BACKEND_SOURCES src/backend/gf_backend_gles3.c)
endif()

set(GRAFT_WARN_FLAGS
  -Wall
  -Wextra
  -Wpedantic
  -Wshadow
  -Wconversion
  -Wstrict-prototypes
  -Wmissing-prototypes
)

function(graft_apply_common_flags target_name)
  target_include_directories(${target_name}
    PUBLIC
      "${CMAKE_CURRENT_SOURCE_DIR}/include"
    PRIVATE
      "${CMAKE_CURRENT_SOURCE_DIR}/src/core"
  )
  target_compile_features(${target_name} PUBLIC c_std_99)
  if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(${target_name} PRIVATE ${GRAFT_WARN_FLAGS} -fvisibility=hidden)
  endif()
  if(GRAFT_GLES2)
    target_compile_definitions(${target_name} PUBLIC GF_GLES2=1)
  endif()
endfunction()

if(GRAFT_SHARED)
  add_library(graft SHARED ${GRAFT_CORE_SOURCES} ${GRAFT_BACKEND_SOURCES})
  graft_apply_common_flags(graft)
  target_compile_definitions(graft PRIVATE GF_BUILDING_DLL=1 PUBLIC GF_SHARED=1)
  target_link_libraries(graft PRIVATE m)
  if(GRAFT_BUILD_GLES3)
    if(ANDROID)
      if(GRAFT_GLES2)
        target_link_libraries(graft PRIVATE GLESv2)
      else()
        target_link_libraries(graft PRIVATE GLESv3)
      endif()
    else()
      find_package(PkgConfig REQUIRED)
      pkg_check_modules(GLESV2 REQUIRED glesv2)
      target_include_directories(graft PRIVATE ${GLESV2_INCLUDE_DIRS})
      target_link_libraries(graft PRIVATE ${GLESV2_LIBRARIES})
    endif()
  endif()
  if(ANDROID)
    graft_apply_android_link_flags(graft)
  elseif(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    target_link_options(graft PRIVATE -Wl,--gc-sections)
  endif()
  add_library(graft::graft ALIAS graft)
else()
  add_library(graft_core STATIC ${GRAFT_CORE_SOURCES})
  graft_apply_common_flags(graft_core)
  target_link_libraries(graft_core PUBLIC m)
  add_library(graft::core ALIAS graft_core)

  if(GRAFT_BUILD_GLES3)
    add_library(graft_backend_gles3 STATIC ${GRAFT_BACKEND_SOURCES})
    graft_apply_common_flags(graft_backend_gles3)
    target_link_libraries(graft_backend_gles3 PUBLIC graft_core)
    if(ANDROID)
      if(GRAFT_GLES2)
        target_link_libraries(graft_backend_gles3 PUBLIC GLESv2)
      else()
        target_link_libraries(graft_backend_gles3 PUBLIC GLESv3)
      endif()
    else()
      find_package(PkgConfig REQUIRED)
      pkg_check_modules(GLESV2 REQUIRED glesv2)
      target_include_directories(graft_backend_gles3 PRIVATE ${GLESV2_INCLUDE_DIRS})
      target_link_libraries(graft_backend_gles3 PUBLIC ${GLESV2_LIBRARIES})
    endif()
    add_library(graft::backend_gles3 ALIAS graft_backend_gles3)
  endif()
endif()

if(GRAFT_BUILD_TESTS AND NOT GRAFT_SHARED)
  enable_testing()
  add_executable(graft_tests
    tests/test_main.c
    tests/test_arena_hash.c
    tests/test_ttf.c
    tests/test_draw.c
    tests/test_ui.c
  )
  target_include_directories(graft_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/tests")
  target_link_libraries(graft_tests PRIVATE graft_core m)
  if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(graft_tests PRIVATE ${GRAFT_WARN_FLAGS})
  endif()
  add_test(NAME graft_unit_tests COMMAND graft_tests)
endif()

if(GRAFT_BUILD_PREVIEW AND GRAFT_BUILD_GLES3 AND NOT GRAFT_SHARED AND NOT ANDROID)
  find_package(PkgConfig QUIET)
  if(PkgConfig_FOUND)
    pkg_check_modules(X11 x11)
    pkg_check_modules(EGL egl)
    pkg_check_modules(GLESV2_PREV glesv2)
  endif()
  if(X11_FOUND AND EGL_FOUND AND GLESV2_PREV_FOUND)
    add_executable(preview_egl_x11 examples/preview_egl_x11.c)
    target_include_directories(preview_egl_x11 PRIVATE
      ${X11_INCLUDE_DIRS}
      ${EGL_INCLUDE_DIRS}
      ${GLESV2_PREV_INCLUDE_DIRS}
    )
    target_link_libraries(preview_egl_x11 PRIVATE
      graft_backend_gles3
      graft_core
      ${X11_LIBRARIES}
      ${EGL_LIBRARIES}
      ${GLESV2_PREV_LIBRARIES}
      m
    )
    if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
      target_compile_options(preview_egl_x11 PRIVATE ${GRAFT_WARN_FLAGS})
    endif()
  endif()
endif()
