# Generates tests/images (docs/milestones/M4-image-decoding.md, 測試圖片集). A
# developer tool: run it after changing it, and commit the images it writes.
qt_add_executable(tsuzuku-make-test-images
    AvifCases.cpp
    Cases.h
    Demo.cpp
    DoublePage.cpp
    Generator.cpp
    Generator.h
    JpegCases.cpp
    JxlCases.cpp
    Memory.cpp
    OtherCases.cpp
    Pattern.cpp
    Pattern.h
    PngCases.cpp
    QtCases.cpp
    Transforms.cpp
    Transforms.h
    WebpCases.cpp
    main.cpp
)
target_link_libraries(tsuzuku-make-test-images
    PRIVATE
        Qt6::Core
        Qt6::Gui
        # Static triplets (macOS, Linux) only provide the -static target.
        $<IF:$<TARGET_EXISTS:libjpeg-turbo::turbojpeg>,libjpeg-turbo::turbojpeg,libjpeg-turbo::turbojpeg-static>
        PkgConfig::JXL
        PNG::PNG
        WebP::webp
        WebP::libwebpmux
        ZLIB::ZLIB
)
tsuzuku_enable_warnings(tsuzuku-make-test-images)
tsuzuku_copy_runtime_dlls(tsuzuku-make-test-images)
