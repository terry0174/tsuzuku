# What the packages hold (docs/milestones/M20-packaging-release.md): installing
# makes the folder the packages are made from. scripts/package-windows.ps1
# installs a release build, adds the third-party notices and checks the result.

if(WIN32)
    # Everything in one folder, beside the executable.
    install(TARGETS tsuzuku RUNTIME DESTINATION .)

    # vcpkg's DLLs (release), without those of its build tools (pkgconf).
    file(GLOB vcpkg_dlls "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/bin/*.dll")
    list(FILTER vcpkg_dlls EXCLUDE REGEX "/pkgconf[^/]*\\.dll$")
    install(FILES ${vcpkg_dlls} DESTINATION .)

    # The compiler's runtime beside the program, as Microsoft allows: the
    # portable package runs without the Visual C++ Redistributable installed.
    # The Universal CRT is part of Windows 10 and later.
    set(CMAKE_INSTALL_SYSTEM_RUNTIME_DESTINATION .)
    set(CMAKE_INSTALL_UCRT_LIBRARIES FALSE)
    include(InstallRequiredSystemLibraries)

    # Qt: its libraries, the plugins the program uses and its zh-TW
    # translation. Not what the program has no use for: TLS and network
    # information (M6-R3), touch input, and the software OpenGL and the
    # shader compilers (the widgets are drawn without the GPU).
    install(CODE [[
        execute_process(
            COMMAND "$<TARGET_FILE:Qt6::windeployqt>"
                    --translations zh_TW --no-compiler-runtime
                    --no-opengl-sw --no-system-d3d-compiler --no-system-dxc-compiler
                    --skip-plugin-types tls,networkinformation,generic
                    "${CMAKE_INSTALL_PREFIX}/tsuzuku.exe"
            COMMAND_ERROR_IS_FATAL ANY
        )
    ]])

    install(FILES "${PROJECT_SOURCE_DIR}/LICENSE" DESTINATION . RENAME LICENSE.txt)
endif()

# For the packaging scripts: the version, the type of the build and where its
# parts are.
if(TARGET tsuzuku-make-notices)
    file(GENERATE OUTPUT "${PROJECT_BINARY_DIR}/package-info.json" CONTENT "{
  \"version\": \"${PROJECT_VERSION}\",
  \"build_type\": \"${CMAKE_BUILD_TYPE}\",
  \"vcpkg_installed\": \"${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}\",
  \"qt_prefix\": \"${QT6_INSTALL_PREFIX}\",
  \"qt_version\": \"${Qt6_VERSION}\",
  \"make_notices\": \"$<TARGET_FILE:tsuzuku-make-notices>\"
}
")
endif()
