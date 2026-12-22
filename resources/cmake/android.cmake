# Android NDK build settings for graft.
#
# Usage example (supported ABIs: arm64-v8a, armeabi-v7a, x86, x86_64):
#   cmake -B build-android-arm64-v8a -G Ninja \
#     -DCMAKE_TOOLCHAIN_FILE="$NDK_HOME/build/cmake/android.toolchain.cmake" \
#     -DANDROID_ABI=arm64-v8a \
#     -DANDROID_PLATFORM=android-21 \
#     -DCMAKE_BUILD_TYPE=Release \
#     -DGRAFT_SHARED=ON
#   cmake --build build-android-arm64-v8a
#
# For GLES 2.0 fallback targets, pass -DGRAFT_GLES2=ON.

if(NOT ANDROID)
  return()
endif()

# Strip unused sections and keep injected .so footprint minimal.
add_compile_options(
  -ffunction-sections
  -fdata-sections
  -fno-asynchronous-unwind-tables
  -fno-unwind-tables
)

if(CMAKE_BUILD_TYPE STREQUAL "Release" OR CMAKE_BUILD_TYPE STREQUAL "MinSizeRel")
  add_compile_options(-Oz)
endif()

# Ensure clean 16KB page-size alignment on Android 15+ devices.
function(graft_apply_android_link_flags target_name)
  target_link_options(${target_name} PRIVATE
    -Wl,--gc-sections
    -Wl,--exclude-libs,ALL
    -Wl,-z,noexecstack
    -Wl,-z,max-page-size=16384
  )
  if(CMAKE_BUILD_TYPE STREQUAL "Release" OR CMAKE_BUILD_TYPE STREQUAL "MinSizeRel")
    target_link_options(${target_name} PRIVATE -Wl,--strip-all)
  endif()
endfunction()

