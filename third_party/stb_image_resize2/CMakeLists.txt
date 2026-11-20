# stb_image_resize2 (README.md): the resizer of the bicubic and Lanczos
# interpolations (docs/milestones/M11-interpolation.md). A header-only library:
# its implementation is compiled once, in src/image/StbImageResize.cpp. Its
# folder is a system include folder, so that its code counts as third-party
# code, as the vcpkg libraries' does (cmake/CompilerWarnings.cmake).
add_library(stb_image_resize2 INTERFACE)
target_include_directories(stb_image_resize2 SYSTEM INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}")

# Its version, for the environment information, from the header's first line
# ("stb_image_resize2 - v2.51 - public domain image resizing"): it has no macro
# for it.
file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/stb_image_resize2.h" stb_image_resize2_line
    LIMIT_COUNT 1 REGEX "stb_image_resize2 - v[0-9]")
if(NOT stb_image_resize2_line MATCHES "stb_image_resize2 - v([0-9]+\\.[0-9]+)")
    message(FATAL_ERROR "Cannot read the version on the first line of stb_image_resize2.h")
endif()
target_compile_definitions(stb_image_resize2 INTERFACE
    TSUZUKU_STB_IMAGE_RESIZE_VERSION="${CMAKE_MATCH_1}"
)
