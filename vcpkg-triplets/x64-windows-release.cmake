# x64-windows with release builds only, used by CI (ci-windows preset): it
# halves the time to build the dependencies from scratch. Local development
# uses the default x64-windows triplet (Debug and release).
set(VCPKG_TARGET_ARCHITECTURE x64)
set(VCPKG_CRT_LINKAGE dynamic)
set(VCPKG_LIBRARY_LINKAGE dynamic)
set(VCPKG_BUILD_TYPE release)
