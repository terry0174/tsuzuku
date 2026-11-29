# Writes THIRD-PARTY-NOTICES for the packages (docs/milestones/
# M20-packaging-release.md, 授權), from Qt's SBOMs, vcpkg's ports and
# third_party/notices.json, with the license texts in resources/licenses.
# The packaging scripts run it; tests/tools/test_MakeNotices.cpp checks it,
# and that this build's Qt and ports have every license text they need.
qt_add_library(tsuzuku_make_notices STATIC
    MakeNotices.cpp
    MakeNotices.h
)
target_include_directories(tsuzuku_make_notices PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(tsuzuku_make_notices PUBLIC Qt6::Core)
tsuzuku_enable_warnings(tsuzuku_make_notices)

qt_add_executable(tsuzuku-make-notices main.cpp)
target_link_libraries(tsuzuku-make-notices PRIVATE tsuzuku_make_notices)
tsuzuku_enable_warnings(tsuzuku-make-notices)
