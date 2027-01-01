# tsuzuku_core: everything except the UI (core/, diagnostics/, and later vfs/,
# image/, ...). It does not link QtWidgets, so code in these modules cannot use
# widgets by accident; only ui/ depends on QtWidgets (docs/project_plan.md).
qt_add_library(tsuzuku_core STATIC
    archive/ArchiveDataCache.cpp
    archive/ArchiveDataCache.h
    archive/ArchiveFactory.cpp
    archive/ArchiveFactory.h
    archive/ArchiveReader.h
    archive/FilenameDecoder.cpp
    archive/FilenameDecoder.h
    archive/LibarchiveReader.cpp
    archive/LibarchiveReader.h
    archive/SharedFile.cpp
    archive/SharedFile.h
    archive/ZipReader.cpp
    archive/ZipReader.h
    core/Allocator.cpp
    core/Allocator.h
    core/AppIdentity.cpp
    core/AppIdentity.h
    core/AppPaths.cpp
    core/AppPaths.h
    core/AtLastPage.h
    core/Application.cpp
    core/Application.h
    core/AutoRotation.h
    core/CommandLine.cpp
    core/CommandLine.h
    core/DisplayMode.h
    core/DoublePageAnimation.h
    core/ExternalProgram.h
    core/FileJob.cpp
    core/FileJob.h
    core/FileOperations.cpp
    core/FileOperations.h
    core/FileTransfer.cpp
    core/FileTransfer.h
    core/Interpolation.h
    core/KeyAction.cpp
    core/KeyAction.h
    core/AnimationSpeed.h
    core/KeyboardShortcutManager.cpp
    core/KeyboardShortcutManager.h
    core/MemoryEstimate.cpp
    core/MemoryEstimate.h
    core/MemoryWatch.cpp
    core/MemoryWatch.h
    core/MouseInput.h
    core/NameFilter.cpp
    core/NameFilter.h
    core/PageBackground.cpp
    core/PageBackground.h
    core/PageGeometry.cpp
    core/PageGeometry.h
    core/PagePairing.cpp
    core/PagePairing.h
    core/PerformancePreset.cpp
    core/PerformancePreset.h
    core/PullMeter.cpp
    core/PullMeter.h
    core/QtPlatform.cpp
    core/QtPlatform.h
    core/ReadingLayout.cpp
    core/ReadingLayout.h
    core/ReadingDirection.h
    core/RunningMark.cpp
    core/RunningMark.h
    core/SearchOptions.h
    core/SettingSteps.cpp
    core/SettingSteps.h
    core/Settings.cpp
    core/Settings.h
    core/ShortcutFile.cpp
    core/ShortcutFile.h
    core/SingleInstance.cpp
    core/SingleInstance.h
    core/Startup.h
    core/SystemMemory.cpp
    core/SystemMemory.h
    core/TerminationWatch.cpp
    core/TerminationWatch.h
    core/ThemePreference.h
    core/UiLanguage.cpp
    core/UiLanguage.h
    core/UndoHistory.cpp
    core/UndoHistory.h
    core/ViewMode.h
    core/WindowLayout.h
    diagnostics/CrashHandler.cpp
    diagnostics/CrashHandler.h
    diagnostics/EnvironmentInfo.cpp
    diagnostics/EnvironmentInfo.h
    diagnostics/ErrorCenter.cpp
    diagnostics/ErrorCenter.h
    diagnostics/LibraryVersions.cpp
    diagnostics/LibraryVersions.h
    diagnostics/LoadError.cpp
    diagnostics/LoadError.h
    diagnostics/LogCategories.cpp
    diagnostics/LogCategories.h
    diagnostics/Logger.cpp
    diagnostics/Logger.h
    diagnostics/LogLevel.h
    diagnostics/StartupTimeline.cpp
    diagnostics/StartupTimeline.h
    image/AnimationDecoder.cpp
    image/AnimationDecoder.h
    image/AnimationFrames.h
    image/AnimationPlayer.cpp
    image/AnimationPlayer.h
    image/ColorManagement.cpp
    image/ColorManagement.h
    image/Decoders.cpp
    image/Decoders.h
    image/FormatSniffer.cpp
    image/FormatSniffer.h
    image/ImageCache.cpp
    image/ImageCache.h
    image/ImageDecoder.h
    image/ImageLoader.cpp
    image/ImageLoader.h
    image/decoders/AvifDecoder.cpp
    image/decoders/AvifDecoder.h
    image/decoders/FileStructure.cpp
    image/decoders/FileStructure.h
    image/decoders/JpegDecoder.cpp
    image/decoders/JpegDecoder.h
    image/decoders/JpegXlDecoder.cpp
    image/decoders/JpegXlDecoder.h
    image/decoders/PngDecoder.cpp
    image/decoders/PngDecoder.h
    image/decoders/QtDecoder.cpp
    image/decoders/QtDecoder.h
    image/decoders/WebpDecoder.cpp
    image/decoders/WebpDecoder.h
    image/Orientation.cpp
    image/Orientation.h
    image/PageLoader.cpp
    image/PageLoader.h
    image/PageSizeScanner.cpp
    image/PageSizeScanner.h
    image/ReadingLoader.cpp
    image/ReadingLoader.h
    image/Resampler.cpp
    image/Resampler.h
    image/StbImageResize.cpp
    image/ThumbnailService.cpp
    image/ThumbnailService.h
    library/BookmarkStore.cpp
    library/BookmarkStore.h
    library/DataFile.h
    library/ReadingHistory.cpp
    library/ReadingHistory.h
    library/SearchHistory.cpp
    library/SearchHistory.h
    utils/NaturalSort.cpp
    utils/NaturalSort.h
    utils/Paths.cpp
    utils/Paths.h
    utils/TaskScheduler.cpp
    utils/TaskScheduler.h
    vfs/ArchiveBackend.cpp
    vfs/ArchiveBackend.h
    vfs/ContentNavigator.cpp
    vfs/ContentNavigator.h
    vfs/FileSystemBackend.cpp
    vfs/FileSystemBackend.h
    vfs/FolderImagesCheck.cpp
    vfs/FolderImagesCheck.h
    vfs/IVfsBackend.h
    vfs/SubfolderSearch.cpp
    vfs/SubfolderSearch.h
    vfs/Vfs.cpp
    vfs/Vfs.h
    vfs/VfsError.cpp
    vfs/VfsError.h
    vfs/VfsNode.cpp
    vfs/VfsNode.h
    vfs/VfsPath.cpp
    vfs/VfsPath.h
)
target_include_directories(tsuzuku_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_compile_definitions(tsuzuku_core PUBLIC TSUZUKU_VERSION="${PROJECT_VERSION}")
target_link_libraries(tsuzuku_core
    PUBLIC
        Qt6::Core
        Qt6::Gui
    PRIVATE
        # Static triplets (macOS, Linux) only provide the -static target.
        $<IF:$<TARGET_EXISTS:libjpeg-turbo::turbojpeg>,libjpeg-turbo::turbojpeg,libjpeg-turbo::turbojpeg-static>
        PNG::PNG
        WebP::webp
        WebP::webpdemux
        avif
        PkgConfig::JXL
        libzip::zip
        LibArchive::LibArchive
        stb_image_resize2
)
target_link_libraries(tsuzuku_core PRIVATE Qt6::Network)  # SingleInstance
if(WIN32)
    # Showing items in Explorer (SHOpenFolderAndSelectItems), and the crash
    # dumps (MiniDumpWriteDump): system libraries.
    target_link_libraries(tsuzuku_core PRIVATE shell32 ole32 dbghelp)
else()
    # Names in archives that are not UTF-8 (archive/FilenameDecoder): part of
    # the C library on Linux, a system library on macOS.
    target_link_libraries(tsuzuku_core PRIVATE Iconv::Iconv)
endif()
if(UNIX AND NOT APPLE)
    # Showing items in the file manager over D-Bus (core/FileOperations, M24):
    # Qt's module, which its platform plugins use too.
    find_package(Qt6 REQUIRED COMPONENTS DBus)
    target_link_libraries(tsuzuku_core PRIVATE Qt6::DBus)
endif()
tsuzuku_enable_warnings(tsuzuku_core)
# Linux: the window's frame Qt draws on Wayland (GNOME, WSLg), which
# ChooseQtPlatform() picks (core/QtPlatform): the program's own (below), a
# copy of Qt 6.12's that needs its private API (third_party/qtwayland-
# adwaita/README.md: updated with Qt).
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    set(TSUZUKU_OWN_WAYLAND_DECORATION ON)
    target_compile_definitions(tsuzuku_core PRIVATE TSUZUKU_WAYLAND_DECORATION="tsuzuku")
endif()

# The fuzz build has only tsuzuku_core: its code is then instrumented for
# libFuzzer, and only the fuzz targets link libFuzzer's runtime.
if(TSUZUKU_BUILD_FUZZERS)
    return()
endif()

# Linux: the window's frame Qt draws on Wayland (GNOME, WSLg), the program's
# copy of Qt's GNOME style, light or dark as the program (third_party/
# qtwayland-adwaita, docs/milestones/M22-critical-fixes.md). It needs Qt's
# private Wayland client headers, and libwayland-client's (libwayland-dev).
if(TSUZUKU_OWN_WAYLAND_DECORATION)
    find_package(Qt6 REQUIRED COMPONENTS DBus GuiPrivate WaylandClient WaylandClientPrivate)
    add_subdirectory("${PROJECT_SOURCE_DIR}/third_party/qtwayland-adwaita"
                     "${PROJECT_BINARY_DIR}/third_party/qtwayland-adwaita")
endif()

# tsuzuku_ui: the widgets.
qt_add_library(tsuzuku_ui STATIC
    ui/AboutDialog.cpp
    ui/AboutDialog.h
    ui/AnimationText.h
    ui/Appearance.cpp
    ui/Appearance.h
    ui/BookmarkBar.cpp
    ui/BookmarkBar.h
    ui/BookmarkBubble.cpp
    ui/BookmarkBubble.h
    ui/BookmarkFolderDialog.cpp
    ui/BookmarkFolderDialog.h
    ui/BookmarkManagerDialog.cpp
    ui/BookmarkManagerDialog.h
    ui/BookmarkPrompts.cpp
    ui/BookmarkPrompts.h
    ui/BookmarkTreeModel.cpp
    ui/BookmarkTreeModel.h
    ui/CategoryList.cpp
    ui/CategoryList.h
    ui/DebugOverlay.cpp
    ui/DebugOverlay.h
    ui/DirectionPicture.cpp
    ui/DirectionPicture.h
    ui/DropTarget.h
    ui/ElidedLabel.cpp
    ui/ElidedLabel.h
    ui/EdgePixelForwarder.cpp
    ui/EdgePixelForwarder.h
    ui/ErrorListDialog.cpp
    ui/ErrorListDialog.h
    ui/ErrorText.cpp
    ui/ErrorText.h
    ui/FileActions.cpp
    ui/FileActions.h
    ui/FileClipboard.cpp
    ui/FileClipboard.h
    ui/FileProgressDialog.cpp
    ui/FileProgressDialog.h
    ui/FolderTreeModel.cpp
    ui/FolderTreeModel.h
    ui/FolderTreeView.cpp
    ui/FolderTreeView.h
    ui/FrozenView.cpp
    ui/FrozenView.h
    ui/IconBar.cpp
    ui/IconBar.h
    ui/Icons.cpp
    ui/Icons.h
    ui/ImageInfoDialog.cpp
    ui/ImageInfoDialog.h
    ui/InterfaceStyle.cpp
    ui/InterfaceStyle.h
    ui/InterpolationText.cpp
    ui/InterpolationText.h
    ui/LoadingIndicator.cpp
    ui/LoadingIndicator.h
    ui/MainWindow.cpp
    ui/MainWindow.h
    ui/MemoryUsageView.cpp
    ui/MemoryUsageView.h
    ui/MenuSection.cpp
    ui/MenuSection.h
    ui/PageErrorView.cpp
    ui/PageErrorView.h
    ui/PageSlider.cpp
    ui/PageSlider.h
    ui/PageSliderPreview.cpp
    ui/PageSliderPreview.h
    ui/PlainText.cpp
    ui/PlainText.h
    ui/PreviewPanel.cpp
    ui/PreviewPanel.h
    ui/ReadingHistoryDialog.cpp
    ui/ReadingHistoryDialog.h
    ui/ReadingHistoryText.cpp
    ui/ReadingHistoryText.h
    ui/ReadingPanel.cpp
    ui/ReadingPanel.h
    ui/ResultsTag.cpp
    ui/ResultsTag.h
    ui/SearchBar.cpp
    ui/SearchBar.h
    ui/SettingsDialog.cpp
    ui/SettingsDialog.h
    ui/ShortcutsPage.cpp
    ui/ShortcutsPage.h
    ui/OverlayScrollBar.cpp
    ui/OverlayScrollBar.h
    ui/SidePanel.cpp
    ui/SidePanel.h
    ui/SizeText.cpp
    ui/SizeText.h
    ui/Screenshot.cpp
    ui/Screenshot.h
    ui/ShowAnimation.cpp
    ui/ShowAnimation.h
    ui/SystemOpen.cpp
    ui/SystemOpen.h
    ui/Theme.cpp
    ui/Theme.h
    ui/ThumbnailDelegate.cpp
    ui/ThumbnailDelegate.h
    ui/ThumbnailModel.cpp
    ui/ThumbnailModel.h
    ui/ThumbnailPanel.cpp
    ui/ThumbnailPanel.h
    ui/ToastStack.cpp
    ui/ToastStack.h
    ui/TreeFindBar.cpp
    ui/TreeFindBar.h
    ui/WelcomeView.cpp
    ui/WelcomeView.h
    ui/WindowSight.cpp
    ui/WindowSight.h
)
target_link_libraries(tsuzuku_ui PUBLIC tsuzuku_core Qt6::Widgets PRIVATE Qt6::Svg)
if(WIN32)
    # The window shown without the system's animation (ui/ShowAnimation.cpp).
    target_link_libraries(tsuzuku_ui PRIVATE dwmapi)
endif()
tsuzuku_enable_warnings(tsuzuku_ui)

# The interface icons (docs/milestones/M3.5-appearance.md, 圖示), under :/icons.
qt_add_resources(tsuzuku_ui "icons"
    PREFIX "/icons"
    BASE "${PROJECT_SOURCE_DIR}/resources/icons"
    FILES
        "${PROJECT_SOURCE_DIR}/resources/icons/archive.svg"
        "${PROJECT_SOURCE_DIR}/resources/icons/autoplay.svg"
        "${PROJECT_SOURCE_DIR}/resources/icons/back.svg"
        "${PROJECT_SOURCE_DIR}/resources/icons/chevrons-right.svg"
        "${PROJECT_SOURCE_DIR}/resources/icons/close.svg"
        "${PROJECT_SOURCE_DIR}/resources/icons/find-next.svg"
        "${PROJECT_SOURCE_DIR}/resources/icons/find-previous.svg"
        "${PROJECT_SOURCE_DIR}/resources/icons/drive.svg"
        "${PROJECT_SOURCE_DIR}/resources/icons/cloud.svg"
        "${PROJECT_SOURCE_DIR}/resources/icons/folder.svg"
        "${PROJECT_SOURCE_DIR}/resources/icons/folder-tree.svg"
        "${PROJECT_SOURCE_DIR}/resources/icons/forward.svg"
        "${PROJECT_SOURCE_DIR}/resources/icons/full-screen.svg"
        "${PROJECT_SOURCE_DIR}/resources/icons/hidden.svg"
        "${PROJECT_SOURCE_DIR}/resources/icons/image.svg"
        "${PROJECT_SOURCE_DIR}/resources/icons/image-error.svg"
        "${PROJECT_SOURCE_DIR}/resources/icons/loop.svg"
        "${PROJECT_SOURCE_DIR}/resources/icons/more.svg"
        "${PROJECT_SOURCE_DIR}/resources/icons/pause.svg"
        "${PROJECT_SOURCE_DIR}/resources/icons/pin.svg"
        "${PROJECT_SOURCE_DIR}/resources/icons/play.svg"
        "${PROJECT_SOURCE_DIR}/resources/icons/preview-mode.svg"
        "${PROJECT_SOURCE_DIR}/resources/icons/reading-mode.svg"
        "${PROJECT_SOURCE_DIR}/resources/icons/refresh.svg"
        "${PROJECT_SOURCE_DIR}/resources/icons/search.svg"
        "${PROJECT_SOURCE_DIR}/resources/icons/star.svg"
        "${PROJECT_SOURCE_DIR}/resources/icons/tsuzuku.svg"
        "${PROJECT_SOURCE_DIR}/resources/icons/star-filled.svg"
        "${PROJECT_SOURCE_DIR}/resources/icons/thumbnail-mode.svg"
        "${PROJECT_SOURCE_DIR}/resources/icons/too-large.svg"
        "${PROJECT_SOURCE_DIR}/resources/icons/unsupported.svg"
        "${PROJECT_SOURCE_DIR}/resources/icons/up.svg"
        "${PROJECT_SOURCE_DIR}/resources/icons/zoom-in.svg"
        "${PROJECT_SOURCE_DIR}/resources/icons/zoom-out.svg"
)

# UI texts are written in English and translated in resources/translations.
# Build the update_translations target to refresh the .ts file from the
# sources of both libraries; the compiled .qm files are embedded in
# tsuzuku_core under :/i18n.
qt_add_translations(tsuzuku_core
    SOURCE_TARGETS tsuzuku_core tsuzuku_ui
    TS_FILES "${PROJECT_SOURCE_DIR}/resources/translations/tsuzuku_zh_TW.ts"
             "${PROJECT_SOURCE_DIR}/resources/translations/tsuzuku_zh_CN.ts"
    RESOURCE_PREFIX "/i18n"
    LUPDATE_OPTIONS -no-obsolete
)

qt_add_executable(tsuzuku main.cpp)
set_target_properties(tsuzuku PROPERTIES
    WIN32_EXECUTABLE ON
    MACOSX_BUNDLE ON
)
target_link_libraries(tsuzuku PRIVATE tsuzuku_ui)
if(TARGET TsuzukuWaylandDecoration)
    # A plugin next to the program, where Qt looks for plugins too
    # (QCoreApplication::libraryPaths()), built with it.
    set_target_properties(TsuzukuWaylandDecoration PROPERTIES
        LIBRARY_OUTPUT_DIRECTORY "$<TARGET_FILE_DIR:tsuzuku>/wayland-decoration-client")
    add_dependencies(tsuzuku TsuzukuWaylandDecoration)
endif()
tsuzuku_enable_warnings(tsuzuku)
# The Windows executable's icon, for Explorer and the shortcuts, and its
# version, for the file's properties (docs/milestones/M20-packaging-release.md).
# The .ico is made from the window's icon by tools/make-icons.
if(WIN32)
    set(TSUZUKU_ICON_FILE "${PROJECT_SOURCE_DIR}/resources/windows/tsuzuku.ico")
    configure_file("${PROJECT_SOURCE_DIR}/resources/windows/tsuzuku.rc.in"
                   "${CMAKE_CURRENT_BINARY_DIR}/tsuzuku.rc" @ONLY)
    target_sources(tsuzuku PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/tsuzuku.rc")
    set_source_files_properties("${CMAKE_CURRENT_BINARY_DIR}/tsuzuku.rc"
                                PROPERTIES OBJECT_DEPENDS "${TSUZUKU_ICON_FILE}")
endif()
tsuzuku_copy_runtime_dlls(tsuzuku)

# Make the build tree runnable on Windows: copy the Qt DLLs, plugins and Qt's
# own zh-TW and zh-CN translations next to the executable.
if(WIN32)
    add_custom_command(TARGET tsuzuku POST_BUILD
        COMMAND Qt6::windeployqt --translations zh_TW,zh_CN --no-compiler-runtime
                "$<TARGET_FILE:tsuzuku>"
        VERBATIM
    )
endif()
