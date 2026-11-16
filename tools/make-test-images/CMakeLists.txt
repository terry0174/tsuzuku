# Generates tests/images (docs/milestones/M4-image-decoding.md, 測試圖片集). A
# developer tool: run it after changing it, and commit the images it writes.
qt_add_executable(tsuzuku-make-test-images
    Generator.cpp
    Generator.h
    Pattern.cpp
    Pattern.h
    main.cpp
)
target_link_libraries(tsuzuku-make-test-images PRIVATE Qt6::Core Qt6::Gui)
tsuzuku_enable_warnings(tsuzuku-make-test-images)
tsuzuku_copy_runtime_dlls(tsuzuku-make-test-images)
