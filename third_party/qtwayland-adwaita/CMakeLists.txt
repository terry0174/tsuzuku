# Qt's adwaita (GNOME) window frame for Wayland, Tsuzuku's copy (README.md):
# a static Qt plugin, which a target linking it imports (qt_add_plugin()
# adds an object library with Q_IMPORT_PLUGIN). Upstream's code: not built
# with the project's warnings.
qt_add_plugin(TsuzukuWaylandDecoration STATIC
    CLASS_NAME QWaylandTsuzukuDecorationPlugin
    main.cpp
    qwaylandadwaitadecoration.cpp
    qwaylandadwaitadecoration_p.h
    tsuzuku.json
)
target_link_libraries(TsuzukuWaylandDecoration PRIVATE
    Qt6::Core
    Qt6::DBus
    Qt6::Gui
    Qt6::GuiPrivate
    Qt6::Svg
    Qt6::WaylandClientPrivate
    tsuzuku_core  # IsDarkPalette()
)
