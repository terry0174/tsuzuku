# x64-windows with release builds only, used by CI (ci-windows preset): it
# halves the time to build the dependencies from scratch. Local development
# uses the default x64-windows triplet (Debug and release).
set(VCPKG_TARGET_ARCHITECTURE x64)
set(VCPKG_CRT_LINKAGE dynamic)
set(VCPKG_LIBRARY_LINKAGE dynamic)
set(VCPKG_BUILD_TYPE release)
# Control Flow Guard and CET compatibility, as the program's own code
# (cmake/ReleaseBuild.cmake; checked when packaging, scripts/
# check-mitigations.ps1). As in x64-windows.cmake.
set(VCPKG_C_FLAGS "/guard:cf")
set(VCPKG_CXX_FLAGS "/guard:cf")
set(VCPKG_LINKER_FLAGS "/guard:cf /CETCOMPAT")
