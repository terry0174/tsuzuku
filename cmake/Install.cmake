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

    # Qt: its libraries, the plugins the program uses and its zh-TW and
    # zh-CN translations. Not what the program has no use for: TLS and network
    # information (M6-R3), touch input, and the software OpenGL and the
    # shader compilers (the widgets are drawn without the GPU); the image
    # formats besides GIF and TIFF, which the program decodes with libraries
    # of its own or not at all (docs/milestones/M31-bug-fixes.md; the
    # installer deletes those an earlier version installed).
    install(CODE [[
        execute_process(
            COMMAND "$<TARGET_FILE:Qt6::windeployqt>"
                    --translations zh_TW,zh_CN --no-compiler-runtime
                    --no-opengl-sw --no-system-d3d-compiler --no-system-dxc-compiler
                    --skip-plugin-types tls,networkinformation,generic
                    --exclude-plugins qicns,qico,qjpeg,qsvg,qtga,qwbmp,qwebp
                    "${CMAKE_INSTALL_PREFIX}/tsuzuku.exe"
            COMMAND_ERROR_IS_FATAL ANY
        )
    ]])

    install(FILES "${PROJECT_SOURCE_DIR}/LICENSE" DESTINATION . RENAME LICENSE.txt)
elseif(UNIX AND NOT APPLE)
    # The usual layout, installed into the AppImage's AppDir/usr
    # (scripts/package-linux.sh adds Qt): the program; its .desktop file and
    # icon under the application ID (core/AppIdentity.h), by which the
    # desktop finds them for the program's windows; the license, where the
    # About dialog looks for it.
    include(GNUInstallDirs)
    set(app_id "io.github.terry0174.Tsuzuku")
    install(TARGETS tsuzuku RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
    install(FILES "${PROJECT_SOURCE_DIR}/resources/linux/${app_id}.desktop"
            DESTINATION "${CMAKE_INSTALL_DATADIR}/applications")
    install(FILES "${PROJECT_SOURCE_DIR}/resources/icons/tsuzuku.svg"
            DESTINATION "${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps"
            RENAME "${app_id}.svg")
    install(FILES "${PROJECT_SOURCE_DIR}/LICENSE"
            DESTINATION "${CMAKE_INSTALL_DATADIR}/doc/tsuzuku" RENAME LICENSE.txt)
    # The program's window frame for Wayland (third_party/qtwayland-adwaita),
    # a plugin: where the AppImage's Qt looks for plugins (usr/plugins).
    if(TARGET TsuzukuWaylandDecoration)
        install(TARGETS TsuzukuWaylandDecoration
                LIBRARY DESTINATION plugins/wayland-decoration-client)
    endif()
endif()

# For the packaging scripts: the version, the type of the build and where its
# parts are; on Windows the program's PDB, kept with each release
# (docs/BUILD.md, 分析當機的傾印檔).
if(TARGET tsuzuku-make-notices)
    set(program_pdb "")
    if(MSVC)
        set(program_pdb "\n  \"program_pdb\": \"$<TARGET_PDB_FILE:tsuzuku>\",")
    endif()
    file(GENERATE OUTPUT "${PROJECT_BINARY_DIR}/package-info.json" CONTENT "{${program_pdb}
  \"version\": \"${PROJECT_VERSION}\",
  \"build_type\": \"${CMAKE_BUILD_TYPE}\",
  \"vcpkg_installed\": \"${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}\",
  \"qt_prefix\": \"${QT6_INSTALL_PREFIX}\",
  \"qt_version\": \"${Qt6_VERSION}\",
  \"make_notices\": \"$<TARGET_FILE:tsuzuku-make-notices>\"
}
")
endif()
