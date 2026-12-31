cmake_minimum_required(VERSION 3.22)

# Must be set before project(); other platforms ignore them.
set(CMAKE_OSX_DEPLOYMENT_TARGET "13.0" CACHE STRING "Minimum macOS version")
set(CMAKE_OSX_ARCHITECTURES "arm64" CACHE STRING "Target architectures (Apple Silicon only)")

# The vcpkg DLLs are copied by tsuzuku_copy_runtime_dlls() instead of vcpkg's
# z-applocal step; see cmake/RuntimeDlls.cmake. Must be set before project(),
# which loads the vcpkg toolchain.
set(VCPKG_APPLOCAL_DEPS OFF)

project(Tsuzuku
    VERSION 1.8.0
    DESCRIPTION "Cross-platform manga viewer"
    LANGUAGES CXX
)

option(TSUZUKU_BUILD_TESTS "Build the unit tests" ON)
option(TSUZUKU_BUILD_TOOLS "Build the developer tools (decode check, test image generator)" ON)
option(TSUZUKU_BUILD_FUZZERS "Build the fuzz targets (libFuzzer and AddressSanitizer; Clang or MSVC)" OFF)
option(TSUZUKU_WARNINGS_AS_ERRORS "Fail the build on any warning in the project's code (off: a newer compiler than CI's)" ON)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Sources are UTF-8. Without /utf-8, MSVC reads BOM-less files in the system
# code page (CP950 on zh-TW Windows) and mangles non-ASCII text.
if(MSVC)
    add_compile_options(/utf-8)
endif()

# Linux: OpenGL as Qt's libraries use it, through libGL.so.1. Otherwise Qt's
# CMake files link GLVND's libOpenGL.so.0 and libGLX.so.0 into the programs:
# they use no OpenGL themselves, but the linker keeps both, as they resolve
# Qt6Gui's GL symbols, and libOpenGL.so.0 is missing on some systems (the
# AppImage did not start on Ubuntu 24.04 without libopengl0, M20).
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    set(OpenGL_GL_PREFERENCE LEGACY)
endif()
# Qt 6.12, as built and tested (M31.5): the code uses what Qt 6.9 and 6.10
# added, and the Wayland frame Qt 6.12's private API.
find_package(Qt6 6.12 REQUIRED COMPONENTS Core Gui Widgets Svg Network LinguistTools)
qt_standard_project_setup(REQUIRES 6.12)

# Image decoders
find_package(libjpeg-turbo CONFIG REQUIRED)
find_package(PNG REQUIRED)
find_package(WebP CONFIG REQUIRED)
find_package(libavif CONFIG REQUIRED)

# libjxl only ships pkg-config files. vcpkg builds pkgconf as a host tool
# (Windows has no pkg-config) and puts it on CMAKE_PROGRAM_PATH; the presets set
# VCPKG_HOST_TRIPLET for that (see CMakePresets.json). FindPkgConfig in
# older CMake versions only searches for "pkg-config", so look for "pkgconf"
# first.
find_program(PKG_CONFIG_EXECUTABLE NAMES pkgconf pkg-config)
find_package(PkgConfig REQUIRED)
pkg_check_modules(JXL REQUIRED IMPORTED_TARGET libjxl libjxl_threads)

# Archives
find_package(libzip CONFIG REQUIRED)
find_package(LibArchive 3.6 REQUIRED)
if(NOT WIN32)
    find_package(Iconv REQUIRED)  # names in archives; Windows converts them itself
endif()

include(cmake/CompilerWarnings.cmake)
include(cmake/RuntimeDlls.cmake)

# The fuzz targets (fuzz/, docs/BUILD.md): everything built here is then
# instrumented with AddressSanitizer and with libFuzzer's coverage, so that
# the fuzzer finds its way into the program's code. Third-party libraries are
# not instrumented.
if(TSUZUKU_BUILD_FUZZERS)
    # Only the fuzz targets link libFuzzer's runtime, which instrumented code
    # needs: the program, the tests and the tools are not built.
    if(TSUZUKU_BUILD_TESTS OR TSUZUKU_BUILD_TOOLS)
        message(FATAL_ERROR "TSUZUKU_BUILD_FUZZERS builds only the fuzz targets: turn "
                            "TSUZUKU_BUILD_TESTS and TSUZUKU_BUILD_TOOLS off (the fuzz presets do)")
    endif()
    if(MSVC)
        # AddressSanitizer does not work with the run-time checks (/RTC) of
        # Debug builds.
        if(CMAKE_BUILD_TYPE STREQUAL "Debug")
            message(FATAL_ERROR "Fuzz with a RelWithDebInfo build: see docs/BUILD.md")
        endif()
        add_compile_options(/fsanitize=address /fsanitize-coverage=inline-8bit-counters
                            /fsanitize-coverage=edge /fsanitize-coverage=trace-cmp
                            /fsanitize-coverage=trace-div)
        add_link_options(/INCREMENTAL:NO)
    elseif(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        add_compile_options(-fsanitize=address,fuzzer-no-link -fno-omit-frame-pointer)
        add_link_options(-fsanitize=address)
    else()
        message(FATAL_ERROR "TSUZUKU_BUILD_FUZZERS needs Clang or MSVC")
    endif()
endif()

# The release build's flags (cmake/ReleaseBuild.cmake), for every target
# below.
include(cmake/ReleaseBuild.cmake)

add_subdirectory(third_party/stb_image_resize2)
add_subdirectory(src)

if(TSUZUKU_BUILD_TOOLS)
    add_subdirectory(tools)
endif()

# What the packages hold; after the tools, whose notices tool the packaging
# scripts run. Not in the fuzz build, which has no program to install.
if(TARGET tsuzuku)
    include(cmake/Install.cmake)
endif()

if(TSUZUKU_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()

if(TSUZUKU_BUILD_FUZZERS)
    add_subdirectory(fuzz)
endif()
