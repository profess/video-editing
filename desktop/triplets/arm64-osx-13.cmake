# Dependencies for the app's baseline (plans/12 D16): Apple Silicon, macOS 13+.
set(VCPKG_TARGET_ARCHITECTURE arm64)
set(VCPKG_CRT_LINKAGE dynamic)
set(VCPKG_LIBRARY_LINKAGE static)
set(VCPKG_CMAKE_SYSTEM_NAME Darwin)
set(VCPKG_OSX_ARCHITECTURES arm64)
set(VCPKG_OSX_DEPLOYMENT_TARGET 13.0)
# Release libraries work in debug builds on macOS; skipping the debug copies halves the build.
set(VCPKG_BUILD_TYPE release)
