# vcpkg's own x64-windows (Debug and release builds), which the local presets
# use, with Control Flow Guard and CET compatibility as in the release's
# x64-windows-release.cmake: the program tried locally is built as the one
# released (docs/milestones/M32-performance-settings.md, 設計重點 7). The rest
# as vcpkg's triplets/x64-windows.cmake.
set(VCPKG_TARGET_ARCHITECTURE x64)
set(VCPKG_CRT_LINKAGE dynamic)
set(VCPKG_LIBRARY_LINKAGE dynamic)
set(VCPKG_PROVIDED_FORTRAN ON)
set(VCPKG_C_FLAGS "/guard:cf")
set(VCPKG_CXX_FLAGS "/guard:cf")
set(VCPKG_LINKER_FLAGS "/guard:cf /CETCOMPAT")
