# The viewer comparison tool (docs/milestones/M19.5-quality.md, 效能的對照).
# What it makes of the frames, the options and the report are in a library,
# so that tests/tools/test_ViewerBench.cpp can check them on every platform;
# the tool itself watches the screen of Windows.
qt_add_library(tsuzuku_viewer_bench STATIC
    ViewerBench.cpp
    ViewerBench.h
)
target_include_directories(tsuzuku_viewer_bench PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(tsuzuku_viewer_bench PUBLIC Qt6::Core)
tsuzuku_enable_warnings(tsuzuku_viewer_bench)

if(WIN32)
    qt_add_executable(tsuzuku-viewer-bench
        Bench.cpp
        Bench.h
        Desktop.cpp
        Desktop.h
        ScreenCapture.cpp
        ScreenCapture.h
        Viewers.cpp
        Viewers.h
        main.cpp
    )
    # Desktop Duplication (Direct3D 11, DXGI) and the programs' versions.
    target_link_libraries(tsuzuku-viewer-bench PRIVATE tsuzuku_viewer_bench d3d11 dxgi version)
    # Tsuzuku's version, for the copy of the Tsuzuku built with it (tsuzuku.exe
    # has none in its resources).
    target_compile_definitions(tsuzuku-viewer-bench PRIVATE TSUZUKU_VERSION="${PROJECT_VERSION}")
    tsuzuku_enable_warnings(tsuzuku-viewer-bench)
    tsuzuku_copy_runtime_dlls(tsuzuku-viewer-bench)
endif()
