# Qt's adwaita (GNOME) window frame for Wayland, Tsuzuku's copy (README.md):
# a Qt plugin, libtsuzuku.so, which Qt loads on Wayland only: next to the
# program (src/CMakeLists.txt) and among the AppImage's plugins
# (cmake/Install.cmake). Not linked into the program, which would then need
# libwayland-client also on X11 (M22's review). Upstream's code: not built
# with the project's warnings.
qt_add_plugin(TsuzukuWaylandDecoration SHARED
    CLASS_NAME QWaylandTsuzukuDecorationPlugin
    main.cpp
    qwaylandadwaitadecoration.cpp
    qwaylandadwaitadecoration_p.h
    tsuzuku.json
)
set_target_properties(TsuzukuWaylandDecoration PROPERTIES OUTPUT_NAME tsuzuku)
# core/QtPlatform.h: IsDarkPalette(), inline.
target_include_directories(TsuzukuWaylandDecoration PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(TsuzukuWaylandDecoration PRIVATE
    Qt6::Core
    Qt6::DBus
    Qt6::Gui
    Qt6::GuiPrivate
    Qt6::Svg
    Qt6::WaylandClientPrivate
)
