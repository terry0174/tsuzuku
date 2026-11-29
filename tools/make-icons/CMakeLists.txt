# Makes the Windows .ico of the program's icon from resources/icons/
# tsuzuku.svg (docs/milestones/M20-packaging-release.md, 程式的圖示). A
# developer tool: run it after changing the SVG, and commit the .ico it
# writes; tests/tools/test_MakeIcons.cpp checks that the two agree.
qt_add_library(tsuzuku_make_icons STATIC
    MakeIcons.cpp
    MakeIcons.h
)
target_include_directories(tsuzuku_make_icons PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(tsuzuku_make_icons PUBLIC Qt6::Gui PRIVATE Qt6::Svg)
tsuzuku_enable_warnings(tsuzuku_make_icons)

qt_add_executable(tsuzuku-make-icons main.cpp)
target_link_libraries(tsuzuku-make-icons PRIVATE tsuzuku_make_icons)
tsuzuku_enable_warnings(tsuzuku-make-icons)
