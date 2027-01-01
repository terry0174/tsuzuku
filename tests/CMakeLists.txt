find_package(Qt6 REQUIRED COMPONENTS Test)

# Adds a Qt Test executable and registers it with CTest:
#   tsuzuku_add_test(<name> SOURCES <files...> LIBRARIES <targets...>)
# The test executables go to build/<preset>/tests/, away from tsuzuku.exe:
# qt_standard_project_setup() puts all executables of a Windows build in one
# folder, but the Qt DLLs and plugins windeployqt copied there would be loaded
# instead of the Qt installation (and they lack the offscreen plugin). Each test
# runs with the Qt bin folder prepended to PATH. The offscreen platform keeps
# widget tests from opening windows on the desktop. QT_FORCE_STDERR_LOGGING
# makes Qt Test print to stdout even without a console (VS Code, CI, AI tools);
# otherwise Windows builds send the output to OutputDebugString and CTest
# shows nothing when a test fails.
function(tsuzuku_add_test name)
    cmake_parse_arguments(PARSE_ARGV 1 arg "" "" "SOURCES;LIBRARIES")
    qt_add_executable(${name} ${arg_SOURCES})
    set_target_properties(${name} PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}")
    target_link_libraries(${name} PRIVATE Qt6::Test ${arg_LIBRARIES})
    target_compile_definitions(${name} PRIVATE TSUZUKU_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
    tsuzuku_enable_warnings(${name})
    tsuzuku_copy_runtime_dlls(${name})
    add_test(NAME ${name} COMMAND ${name})
    set_tests_properties(${name} PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_FORCE_STDERR_LOGGING=1"
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>"
    )
endfunction()

tsuzuku_add_test(test_ArchiveDataCache
    SOURCES archive/test_ArchiveDataCache.cpp
    LIBRARIES tsuzuku_core
)
tsuzuku_add_test(test_ArchiveFactory
    SOURCES archive/test_ArchiveFactory.cpp archive/LibarchiveWriter.h archive/ZipWriter.h
    LIBRARIES tsuzuku_core LibArchive::LibArchive
)
tsuzuku_add_test(test_FilenameDecoder
    SOURCES archive/test_FilenameDecoder.cpp
    LIBRARIES tsuzuku_core
)
tsuzuku_add_test(test_SharedFile
    SOURCES archive/test_SharedFile.cpp
    LIBRARIES tsuzuku_core
)
tsuzuku_add_test(test_ZipReader
    SOURCES archive/test_ZipReader.cpp archive/ZipWriter.h
    LIBRARIES tsuzuku_core
)
tsuzuku_add_test(test_LibarchiveReader
    SOURCES archive/test_LibarchiveReader.cpp archive/LibarchiveWriter.h
    LIBRARIES tsuzuku_core LibArchive::LibArchive
)
tsuzuku_add_test(test_ZipWriter
    SOURCES archive/test_ZipWriter.cpp archive/ZipWriter.h
    LIBRARIES Qt6::Core libzip::zip
)
tsuzuku_add_test(test_AppPaths
    SOURCES core/test_AppPaths.cpp
    LIBRARIES tsuzuku_core
)
tsuzuku_add_test(test_Application
    SOURCES core/test_Application.cpp
    LIBRARIES tsuzuku_core
)
tsuzuku_add_test(test_CommandLine
    SOURCES core/test_CommandLine.cpp
    LIBRARIES tsuzuku_core
)
tsuzuku_add_test(test_FileJob
    SOURCES core/test_FileJob.cpp
    LIBRARIES tsuzuku_core
)
tsuzuku_add_test(test_FileOperations
    SOURCES core/test_FileOperations.cpp core/FakeJobControl.h core/FakeShell.h core/RawNames.h
    LIBRARIES tsuzuku_core
)
tsuzuku_add_test(test_FileTransfer
    SOURCES core/test_FileTransfer.cpp core/FakeJobControl.h core/FakeShell.h core/RawNames.h
    LIBRARIES tsuzuku_core
)
tsuzuku_add_test(test_UiLanguage
    SOURCES core/test_UiLanguage.cpp
    LIBRARIES tsuzuku_core
)
tsuzuku_add_test(test_UndoHistory
    SOURCES core/test_UndoHistory.cpp core/FakeJobControl.h core/FakeShell.h
    LIBRARIES tsuzuku_core
)
tsuzuku_add_test(test_KeyboardShortcutManager
    SOURCES core/test_KeyboardShortcutManager.cpp core/ShortcutKeys.h
    LIBRARIES tsuzuku_core
)
tsuzuku_add_test(test_ShortcutFile
    SOURCES core/test_ShortcutFile.cpp core/ShortcutKeys.h
    LIBRARIES tsuzuku_core
)
tsuzuku_add_test(test_PageGeometry
    SOURCES core/test_PageGeometry.cpp
    LIBRARIES tsuzuku_core
)
tsuzuku_add_test(test_PagePairing
    SOURCES core/test_PagePairing.cpp
    LIBRARIES tsuzuku_core
)
tsuzuku_add_test(test_PullMeter
    SOURCES core/test_PullMeter.cpp
    LIBRARIES tsuzuku_core
)
tsuzuku_add_test(test_ReadingLayout
    SOURCES core/test_ReadingLayout.cpp
    LIBRARIES tsuzuku_core
)
tsuzuku_add_test(test_Settings
    SOURCES core/test_Settings.cpp
    LIBRARIES tsuzuku_core
)
tsuzuku_add_test(test_SingleInstance
    SOURCES core/test_SingleInstance.cpp
    LIBRARIES tsuzuku_core Qt6::Network
)
# The installed program's mark for the uninstaller: Windows (M31.5).
if(WIN32)
    tsuzuku_add_test(test_RunningMark
        SOURCES core/test_RunningMark.cpp
        LIBRARIES tsuzuku_core
    )
endif()
# The system asking the program to end: Linux and macOS (M31.5).
if(NOT WIN32)
    tsuzuku_add_test(test_TerminationWatch
        SOURCES core/test_TerminationWatch.cpp
        LIBRARIES tsuzuku_core
    )
endif()
tsuzuku_add_test(test_NameFilter
    SOURCES core/test_NameFilter.cpp
    LIBRARIES tsuzuku_core
)
tsuzuku_add_test(test_MemoryEstimate
    SOURCES core/test_MemoryEstimate.cpp
    LIBRARIES tsuzuku_core
)
tsuzuku_add_test(test_SystemMemory
    SOURCES core/test_SystemMemory.cpp
    LIBRARIES tsuzuku_core
)
tsuzuku_add_test(test_Allocator
    SOURCES core/test_Allocator.cpp
    LIBRARIES tsuzuku_core
)
tsuzuku_add_test(test_AppIdentity
    SOURCES core/test_AppIdentity.cpp
    LIBRARIES tsuzuku_core
)
tsuzuku_add_test(test_MemoryWatch
    SOURCES core/test_MemoryWatch.cpp
    LIBRARIES tsuzuku_core
)
tsuzuku_add_test(test_QtPlatform
    SOURCES core/test_QtPlatform.cpp
    LIBRARIES tsuzuku_core
)
if(TARGET TsuzukuWaylandDecoration)
    # Linux: the program's window frame, a plugin; the test reads its file.
    target_compile_definitions(test_QtPlatform PRIVATE
        TSUZUKU_DECORATION_PLUGIN="$<TARGET_FILE:TsuzukuWaylandDecoration>")
    add_dependencies(test_QtPlatform TsuzukuWaylandDecoration)
endif()
tsuzuku_add_test(test_SettingSteps
    SOURCES core/test_SettingSteps.cpp
    LIBRARIES tsuzuku_core
)
tsuzuku_add_test(test_PerformancePreset
    SOURCES core/test_PerformancePreset.cpp
    LIBRARIES tsuzuku_core
)
tsuzuku_add_test(test_CrashHandler
    SOURCES diagnostics/test_CrashHandler.cpp
    LIBRARIES tsuzuku_core
)
tsuzuku_add_test(test_EnvironmentInfo
    SOURCES diagnostics/test_EnvironmentInfo.cpp
    LIBRARIES tsuzuku_core
)
tsuzuku_add_test(test_ErrorCenter
    SOURCES diagnostics/test_ErrorCenter.cpp
    LIBRARIES tsuzuku_core
)
tsuzuku_add_test(test_Logger
    SOURCES diagnostics/test_Logger.cpp
    LIBRARIES tsuzuku_core
)
tsuzuku_add_test(test_StartupTimeline
    SOURCES diagnostics/test_StartupTimeline.cpp
    LIBRARIES tsuzuku_core
)
tsuzuku_add_test(test_AvifDecoder
    SOURCES image/test_AvifDecoder.cpp image/DecoderTestSupport.h image/ImageCompare.h image/TestImages.h
    LIBRARIES tsuzuku_core
)
tsuzuku_add_test(test_ColorManagement
    SOURCES image/test_ColorManagement.cpp image/ImageCompare.h image/TestImages.h
    LIBRARIES tsuzuku_core
)
tsuzuku_add_test(test_Decoders
    SOURCES image/test_Decoders.cpp
    LIBRARIES tsuzuku_core
)
tsuzuku_add_test(test_FileStructure
    SOURCES image/test_FileStructure.cpp image/TestImages.h
    LIBRARIES tsuzuku_core
)
tsuzuku_add_test(test_FormatSniffer
    SOURCES image/test_FormatSniffer.cpp
    LIBRARIES tsuzuku_core
)
# It also writes a lossless JPEG with libjpeg-turbo.
tsuzuku_add_test(test_JpegDecoder
    SOURCES image/test_JpegDecoder.cpp image/DecoderTestSupport.h image/ImageCompare.h image/TestImages.h
    LIBRARIES
        tsuzuku_core
        $<IF:$<TARGET_EXISTS:libjpeg-turbo::turbojpeg>,libjpeg-turbo::turbojpeg,libjpeg-turbo::turbojpeg-static>
)
tsuzuku_add_test(test_AnimationDecoder
    SOURCES image/test_AnimationDecoder.cpp image/DecoderTestSupport.h image/ImageCompare.h image/TestImages.h
    LIBRARIES tsuzuku_core
)
tsuzuku_add_test(test_AnimationPlayer
    SOURCES image/test_AnimationPlayer.cpp image/TestImages.h vfs/FakeBackend.h
    LIBRARIES tsuzuku_core
)
tsuzuku_add_test(test_ImageLoader
    SOURCES image/test_ImageLoader.cpp image/DecoderTestSupport.h image/ImageCompare.h image/TestImages.h
    LIBRARIES tsuzuku_core
)
tsuzuku_add_test(test_JpegXlDecoder
    SOURCES image/test_JpegXlDecoder.cpp image/DecoderTestSupport.h image/ImageCompare.h image/TestImages.h
    LIBRARIES tsuzuku_core PkgConfig::JXL  # the encoder, for images made in the tests
)
tsuzuku_add_test(test_PngDecoder
    SOURCES image/test_PngDecoder.cpp image/DecoderTestSupport.h image/ImageCompare.h image/TestImages.h
    LIBRARIES tsuzuku_core
)
tsuzuku_add_test(test_QtDecoder
    SOURCES image/test_QtDecoder.cpp image/DecoderTestSupport.h image/ImageCompare.h image/TestImages.h
    LIBRARIES tsuzuku_core
)
tsuzuku_add_test(test_WebpDecoder
    SOURCES image/test_WebpDecoder.cpp image/DecoderTestSupport.h image/ImageCompare.h image/TestImages.h
    LIBRARIES tsuzuku_core
)
tsuzuku_add_test(test_Orientation
    SOURCES image/test_Orientation.cpp
    LIBRARIES tsuzuku_core
)
tsuzuku_add_test(test_ThumbnailService
    SOURCES image/test_ThumbnailService.cpp image/TestImages.h vfs/FakeBackend.h
    LIBRARIES tsuzuku_core
)
tsuzuku_add_test(test_PageLoader
    SOURCES image/test_PageLoader.cpp image/TestImages.h vfs/FakeBackend.h
    LIBRARIES tsuzuku_core
)
tsuzuku_add_test(test_PageSizeScanner
    SOURCES image/test_PageSizeScanner.cpp image/TestImages.h vfs/FakeBackend.h
    LIBRARIES tsuzuku_core
)
tsuzuku_add_test(test_ReadingLoader
    SOURCES image/test_ReadingLoader.cpp image/TestImages.h vfs/FakeBackend.h
    LIBRARIES tsuzuku_core
)
tsuzuku_add_test(test_ImageCache
    SOURCES image/test_ImageCache.cpp
    LIBRARIES tsuzuku_core
)
tsuzuku_add_test(test_Resampler
    SOURCES image/test_Resampler.cpp
    LIBRARIES tsuzuku_core
)
tsuzuku_add_test(test_ImageCompare
    SOURCES image/test_ImageCompare.cpp image/ImageCompare.h image/TestImages.h
    LIBRARIES Qt6::Gui
)
tsuzuku_add_test(test_ReadingHistory
    SOURCES library/test_ReadingHistory.cpp
    LIBRARIES tsuzuku_core
)
tsuzuku_add_test(test_SearchHistory
    SOURCES library/test_SearchHistory.cpp
    LIBRARIES tsuzuku_core
)
tsuzuku_add_test(test_BookmarkStore
    SOURCES library/test_BookmarkStore.cpp
    LIBRARIES tsuzuku_core
)
tsuzuku_add_test(test_NaturalSort
    SOURCES utils/test_NaturalSort.cpp
    LIBRARIES tsuzuku_core
)
tsuzuku_add_test(test_TaskScheduler
    SOURCES utils/test_TaskScheduler.cpp
    LIBRARIES tsuzuku_core
)
tsuzuku_add_test(test_ArchiveBackend
    SOURCES vfs/test_ArchiveBackend.cpp archive/LibarchiveWriter.h archive/ZipWriter.h
    LIBRARIES tsuzuku_core LibArchive::LibArchive
)
tsuzuku_add_test(test_ContentNavigator
    SOURCES vfs/test_ContentNavigator.cpp vfs/FakeBackend.h
    LIBRARIES tsuzuku_core
)
tsuzuku_add_test(test_FileSystemBackend
    SOURCES vfs/test_FileSystemBackend.cpp core/RawNames.h
    LIBRARIES tsuzuku_core
)
tsuzuku_add_test(test_FolderImagesCheck
    SOURCES vfs/test_FolderImagesCheck.cpp vfs/FakeBackend.h
    LIBRARIES tsuzuku_core
)
tsuzuku_add_test(test_Sorting
    SOURCES vfs/test_Sorting.cpp
    LIBRARIES tsuzuku_core
)
tsuzuku_add_test(test_SubfolderSearch
    SOURCES vfs/test_SubfolderSearch.cpp vfs/FakeBackend.h
    LIBRARIES tsuzuku_core
)
tsuzuku_add_test(test_Vfs
    SOURCES vfs/test_Vfs.cpp vfs/FakeBackend.h
    LIBRARIES tsuzuku_core
)
tsuzuku_add_test(test_VfsTypes
    SOURCES vfs/test_VfsTypes.cpp
    LIBRARIES tsuzuku_core
)
tsuzuku_add_test(test_Translations
    SOURCES resources/test_Translations.cpp
    LIBRARIES tsuzuku_core
)
# The installer's script against the types the program reads (docs/milestones/
# M20-packaging-release.md); a text file, checked on every platform.
tsuzuku_add_test(test_WindowsInstaller
    SOURCES resources/test_WindowsInstaller.cpp
    LIBRARIES tsuzuku_core
)
# The executable's icon and version (docs/milestones/M20-packaging-release.md).
if(WIN32)
    tsuzuku_add_test(test_WindowsResources
        SOURCES resources/test_WindowsResources.cpp
        LIBRARIES Version
    )
    target_compile_definitions(test_WindowsResources PRIVATE
        TSUZUKU_EXE="$<TARGET_FILE:tsuzuku>"
        TSUZUKU_VERSION="${PROJECT_VERSION}"
    )
    add_dependencies(test_WindowsResources tsuzuku)
endif()
tsuzuku_add_test(test_Appearance
    SOURCES ui/test_Appearance.cpp
    LIBRARIES tsuzuku_ui
)
tsuzuku_add_test(test_AboutDialog
    SOURCES ui/test_AboutDialog.cpp
    LIBRARIES tsuzuku_ui
)
tsuzuku_add_test(test_BookmarkBar
    SOURCES ui/test_BookmarkBar.cpp ui/FakeBookmarkPrompts.h
    LIBRARIES tsuzuku_ui
)
tsuzuku_add_test(test_BookmarkBubble
    SOURCES ui/test_BookmarkBubble.cpp ui/FakeBookmarkPrompts.h
    LIBRARIES tsuzuku_ui
)
tsuzuku_add_test(test_BookmarkFolderDialog
    SOURCES ui/test_BookmarkFolderDialog.cpp ui/FakeBookmarkPrompts.h
    LIBRARIES tsuzuku_ui
)
tsuzuku_add_test(test_BookmarkManagerDialog
    SOURCES ui/test_BookmarkManagerDialog.cpp ui/FakeBookmarkPrompts.h
    LIBRARIES tsuzuku_ui
)
tsuzuku_add_test(test_BookmarkPrompts
    SOURCES ui/test_BookmarkPrompts.cpp
    LIBRARIES tsuzuku_ui
)
tsuzuku_add_test(test_BookmarkTreeModel
    SOURCES ui/test_BookmarkTreeModel.cpp
    LIBRARIES tsuzuku_ui
)
tsuzuku_add_test(test_MainWindow
    SOURCES ui/test_MainWindow.cpp archive/ZipWriter.h image/TestImages.h core/RawNames.h
    LIBRARIES tsuzuku_ui
)
tsuzuku_add_test(test_Screenshot
    SOURCES ui/test_Screenshot.cpp
    LIBRARIES tsuzuku_ui
)
tsuzuku_add_test(test_FolderTreeModel
    SOURCES ui/test_FolderTreeModel.cpp vfs/FakeBackend.h
    LIBRARIES tsuzuku_ui
)
tsuzuku_add_test(test_FolderTreeView
    SOURCES ui/test_FolderTreeView.cpp vfs/FakeBackend.h
    LIBRARIES tsuzuku_ui
)
tsuzuku_add_test(test_ThumbnailModel
    SOURCES ui/test_ThumbnailModel.cpp image/TestImages.h vfs/FakeBackend.h
    LIBRARIES tsuzuku_ui
)
tsuzuku_add_test(test_FileActions
    SOURCES ui/test_FileActions.cpp archive/LibarchiveWriter.h archive/ZipWriter.h
            core/FakeShell.h image/TestImages.h
    LIBRARIES tsuzuku_ui LibArchive::LibArchive
)
tsuzuku_add_test(test_FileClipboard
    SOURCES ui/test_FileClipboard.cpp
    LIBRARIES tsuzuku_ui
)
tsuzuku_add_test(test_CategoryList
    SOURCES ui/test_CategoryList.cpp
    LIBRARIES tsuzuku_ui
)
tsuzuku_add_test(test_ElidedLabel
    SOURCES ui/test_ElidedLabel.cpp
    LIBRARIES tsuzuku_ui
)
tsuzuku_add_test(test_ToastStack
    SOURCES ui/test_ToastStack.cpp
    LIBRARIES tsuzuku_ui
)
tsuzuku_add_test(test_InterfaceStyle
    SOURCES ui/test_InterfaceStyle.cpp
    LIBRARIES tsuzuku_ui
)
tsuzuku_add_test(test_MenuSection
    SOURCES ui/test_MenuSection.cpp
    LIBRARIES tsuzuku_ui
)
tsuzuku_add_test(test_WindowSight
    SOURCES ui/test_WindowSight.cpp
    LIBRARIES tsuzuku_ui
)
tsuzuku_add_test(test_FrozenView
    SOURCES ui/test_FrozenView.cpp
    LIBRARIES tsuzuku_ui
)
tsuzuku_add_test(test_LoadingIndicator
    SOURCES ui/test_LoadingIndicator.cpp
    LIBRARIES tsuzuku_ui
)
tsuzuku_add_test(test_SearchBar
    SOURCES ui/test_SearchBar.cpp
    LIBRARIES tsuzuku_ui
)

tsuzuku_add_test(test_TreeFindBar
    SOURCES ui/test_TreeFindBar.cpp
    LIBRARIES tsuzuku_ui
)

tsuzuku_add_test(test_OverlayScrollBar
    SOURCES ui/test_OverlayScrollBar.cpp
    LIBRARIES tsuzuku_ui
)

tsuzuku_add_test(test_EdgePixelForwarder
    SOURCES ui/test_EdgePixelForwarder.cpp
    LIBRARIES tsuzuku_ui
)
tsuzuku_add_test(test_FileProgressDialog
    SOURCES ui/test_FileProgressDialog.cpp
    LIBRARIES tsuzuku_ui
)
tsuzuku_add_test(test_SettingsDialog
    SOURCES ui/test_SettingsDialog.cpp
    LIBRARIES tsuzuku_ui
)
# Offscreen with two screens (initMain()): apart from test_SettingsDialog.
tsuzuku_add_test(test_SettingsDialogScreens
    SOURCES ui/test_SettingsDialogScreens.cpp
    LIBRARIES tsuzuku_ui
)
tsuzuku_add_test(test_SystemOpen
    SOURCES ui/test_SystemOpen.cpp
    LIBRARIES tsuzuku_ui
)
tsuzuku_add_test(test_SizeText
    SOURCES ui/test_SizeText.cpp
    LIBRARIES tsuzuku_ui
)
tsuzuku_add_test(test_ThumbnailPanel
    SOURCES ui/test_ThumbnailPanel.cpp image/TestImages.h vfs/FakeBackend.h
    LIBRARIES tsuzuku_ui
)
tsuzuku_add_test(test_PageSlider
    SOURCES ui/test_PageSlider.cpp
    LIBRARIES tsuzuku_ui
)
tsuzuku_add_test(test_PageSliderPreview
    SOURCES ui/test_PageSliderPreview.cpp image/TestImages.h vfs/FakeBackend.h
    LIBRARIES tsuzuku_ui
)
tsuzuku_add_test(test_PreviewPanel
    SOURCES ui/test_PreviewPanel.cpp image/TestImages.h vfs/FakeBackend.h
    LIBRARIES tsuzuku_ui WebP::webp  # the encoder, for a page made in the tests
)
tsuzuku_add_test(test_ReadingPanel
    SOURCES ui/test_ReadingPanel.cpp vfs/FakeBackend.h
    LIBRARIES tsuzuku_ui
)
tsuzuku_add_test(test_DebugOverlay
    SOURCES ui/test_DebugOverlay.cpp
    LIBRARIES tsuzuku_ui
)
tsuzuku_add_test(test_Theme
    SOURCES ui/test_Theme.cpp
    LIBRARIES tsuzuku_ui
)
tsuzuku_add_test(test_ThumbnailDelegate
    SOURCES ui/test_ThumbnailDelegate.cpp
    LIBRARIES tsuzuku_ui
)
tsuzuku_add_test(test_Icons
    SOURCES ui/test_Icons.cpp
    LIBRARIES tsuzuku_ui
)
tsuzuku_add_test(test_ErrorText
    SOURCES ui/test_ErrorText.cpp
    LIBRARIES tsuzuku_ui
)
tsuzuku_add_test(test_PlainText
    SOURCES ui/test_PlainText.cpp
    LIBRARIES tsuzuku_ui
)
tsuzuku_add_test(test_PageErrorView
    SOURCES ui/test_PageErrorView.cpp
    LIBRARIES tsuzuku_ui
)
# Offscreen with two screens of other scales (initMain()).
tsuzuku_add_test(test_PageErrorViewScreens
    SOURCES ui/test_PageErrorViewScreens.cpp
    LIBRARIES tsuzuku_ui
)
tsuzuku_add_test(test_InterpolationText
    SOURCES ui/test_InterpolationText.cpp
    LIBRARIES tsuzuku_ui
)
tsuzuku_add_test(test_ReadingHistoryText
    SOURCES ui/test_ReadingHistoryText.cpp
    LIBRARIES tsuzuku_ui
)
tsuzuku_add_test(test_ReadingHistoryDialog
    SOURCES ui/test_ReadingHistoryDialog.cpp
    LIBRARIES tsuzuku_ui
)
tsuzuku_add_test(test_WelcomeView
    SOURCES ui/test_WelcomeView.cpp
    LIBRARIES tsuzuku_ui
)
tsuzuku_add_test(test_ShowAnimation
    SOURCES ui/test_ShowAnimation.cpp
    LIBRARIES tsuzuku_ui
)
tsuzuku_add_test(test_ErrorListDialog
    SOURCES ui/test_ErrorListDialog.cpp
    LIBRARIES tsuzuku_ui
)
tsuzuku_add_test(test_ImageInfoDialog
    SOURCES ui/test_ImageInfoDialog.cpp image/TestImages.h
    LIBRARIES tsuzuku_ui
)

# The tools are built unless TSUZUKU_BUILD_TOOLS is off.
if(TARGET tsuzuku_decode_check)
    tsuzuku_add_test(test_DecodeCheck
        SOURCES tools/test_DecodeCheck.cpp archive/ZipWriter.h image/ImageCompare.h
                image/TestImages.h
        LIBRARIES tsuzuku_decode_check
    )
endif()
if(TARGET tsuzuku_make_icons)
    tsuzuku_add_test(test_MakeIcons
        SOURCES tools/test_MakeIcons.cpp
        LIBRARIES tsuzuku_make_icons
    )
endif()
if(TARGET tsuzuku_make_notices)
    tsuzuku_add_test(test_MakeNotices
        SOURCES tools/test_MakeNotices.cpp
        LIBRARIES tsuzuku_make_notices
    )
    # This build's Qt and ports: every license text they need is there.
    target_compile_definitions(test_MakeNotices PRIVATE
        TSUZUKU_VCPKG_INSTALLED_DIR="${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}"
        TSUZUKU_QT_SBOM_DIR="${QT6_INSTALL_PREFIX}/sbom"
        TSUZUKU_QT_VERSION="${Qt6_VERSION}"
    )
endif()
if(TARGET tsuzuku_memory_check)
    tsuzuku_add_test(test_MemoryCheck
        SOURCES tools/test_MemoryCheck.cpp
        LIBRARIES tsuzuku_memory_check
    )
endif()
if(TARGET tsuzuku_viewer_bench)
    tsuzuku_add_test(test_ViewerBench
        SOURCES tools/test_ViewerBench.cpp
        LIBRARIES tsuzuku_viewer_bench
    )
endif()
