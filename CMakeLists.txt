cmake_minimum_required(VERSION 3.21)

# Must be set before project(); other platforms ignore them.
set(CMAKE_OSX_DEPLOYMENT_TARGET "13.0" CACHE STRING "Minimum macOS version")
set(CMAKE_OSX_ARCHITECTURES "arm64" CACHE STRING "Target architectures (Apple Silicon only)")

project(Tsuzuku
    VERSION 0.1.0
    DESCRIPTION "Cross-platform manga viewer"
    LANGUAGES CXX
)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Sources are UTF-8. Without /utf-8, MSVC reads BOM-less files in the system
# code page (CP950 on zh-TW Windows) and mangles non-ASCII text.
if(MSVC)
    add_compile_options(/utf-8)
endif()

find_package(Qt6 6.8 REQUIRED COMPONENTS Core Gui Widgets)
qt_standard_project_setup(REQUIRES 6.8)

# Image decoders
find_package(libjpeg-turbo CONFIG REQUIRED)
find_package(PNG REQUIRED)
find_package(WebP CONFIG REQUIRED)
find_package(libavif CONFIG REQUIRED)

# libjxl only ships pkg-config files. vcpkg builds pkgconf as a host tool
# (Windows has no pkg-config) and puts it on CMAKE_PROGRAM_PATH, but
# FindPkgConfig in older CMake versions (such as 3.21) only searches for
# "pkg-config", so look for "pkgconf" first.
find_program(PKG_CONFIG_EXECUTABLE NAMES pkgconf pkg-config)
find_package(PkgConfig REQUIRED)
pkg_check_modules(JXL REQUIRED IMPORTED_TARGET libjxl libjxl_threads)

# Archives
find_package(libzip CONFIG REQUIRED)
find_package(LibArchive 3.6 REQUIRED)

qt_add_executable(tsuzuku src/main.cpp)
set_target_properties(tsuzuku PROPERTIES
    WIN32_EXECUTABLE ON
    MACOSX_BUNDLE ON
)
target_compile_definitions(tsuzuku PRIVATE TSUZUKU_VERSION="${PROJECT_VERSION}")
target_link_libraries(tsuzuku PRIVATE
    Qt6::Widgets
    # Static triplets (macOS, Linux) only provide the -static target.
    $<IF:$<TARGET_EXISTS:libjpeg-turbo::turbojpeg>,libjpeg-turbo::turbojpeg,libjpeg-turbo::turbojpeg-static>
    PNG::PNG
    WebP::webp
    WebP::webpdemux
    avif
    PkgConfig::JXL
    libzip::zip
    LibArchive::LibArchive
)

# Make the build tree runnable on Windows: copy the Qt DLLs and plugins next to
# the executable. vcpkg already copies its own DLLs.
if(WIN32)
    add_custom_command(TARGET tsuzuku POST_BUILD
        COMMAND Qt6::windeployqt --no-translations --no-compiler-runtime
                "$<TARGET_FILE:tsuzuku>"
        VERBATIM
    )
endif()
