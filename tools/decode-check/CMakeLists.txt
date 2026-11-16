# The decode check tool (docs/milestones/M4-image-decoding.md, 解碼檢查工具). The
# work is in a library, so that tests/tools/test_DecodeCheck.cpp can run it.
qt_add_library(tsuzuku_decode_check STATIC
    DecodeCheck.cpp
    DecodeCheck.h
)
target_include_directories(tsuzuku_decode_check PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(tsuzuku_decode_check PUBLIC tsuzuku_core)
tsuzuku_enable_warnings(tsuzuku_decode_check)

qt_add_executable(tsuzuku-decode-check main.cpp)
target_link_libraries(tsuzuku-decode-check PRIVATE tsuzuku_decode_check)
tsuzuku_enable_warnings(tsuzuku-decode-check)
tsuzuku_copy_runtime_dlls(tsuzuku-decode-check)
