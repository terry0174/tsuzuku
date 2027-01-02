# Overlay of the upstream libavif port: microsoft/vcpkg ports/libavif at
# commit f7892cd41e6cc68fc864df119dc03b9d2b1ce9d5 (MIT License, see
# LICENSE-vcpkg.txt), which has libavif 1.4.2; the port is the same at
# 9fa95bf687fa6ae7f2da0673a8067e5fc1515c27, the baseline since M18.4.
# Changes:
# - image-timing-cursor.patch (docs/milestones/M24-core-fixes.md, work item
#   2): an image's timing is found from where the previous lookup ended in
#   the table of times, instead of from its first entry for each image
#   before it; the results are the same. Check it again when libavif is
#   updated (docs/BUILD.md, 更新相依套件).
# - limit-items.patch (docs/milestones/M31-bug-fixes.md, work item 2): at most
#   8192 items in a meta box (AVIF_RESULT_NOT_IMPLEMENTED past them), as
#   finding an item goes through all those before it.
# - limit-tile-size.patch (docs/milestones/M31-bug-fixes.md, work item 2;
#   docs/milestones/M33.5-bug-fixes.md, work item 2): a tile decoded at most
#   as large as its item declares (dav1d's frame size limit), single images
#   and sequences as well as a grid's tiles; a tile of a grid no larger than
#   the grid, its edges rounded up to a multiple of 64.
# - limit-extents.patch (docs/milestones/M33.5-bug-fixes.md, work item 2): at
#   most one extent of no bytes for an item and 65536 extents in an item
#   location box (AVIF_RESULT_NOT_IMPLEMENTED past them).
vcpkg_from_github(
    OUT_SOURCE_PATH SOURCE_PATH
    REPO AOMediaCodec/libavif
    REF "v${VERSION}"
    SHA512 cbf31827884058acc54d3b1fa0f2059f022691609a76e0f913981d5b8c1be60f52069a25b61c888c09e963161d1f4c9bf692c0716ab0ee067a4ccaa4e36d9ce1
    HEAD_REF master
    PATCHES
        dependencies.diff
        disable-source-utf8.patch
        image-timing-cursor.patch
        limit-items.patch
        limit-tile-size.patch
        limit-extents.patch
)
file(REMOVE_RECURSE "${SOURCE_PATH}/third_party")

set(FEATURE_OPTIONS "")
if("aom" IN_LIST FEATURES)
    list(APPEND FEATURE_OPTIONS "-DAVIF_CODEC_AOM=SYSTEM")
endif()
if("dav1d" IN_LIST FEATURES)
    list(APPEND FEATURE_OPTIONS "-DAVIF_CODEC_DAV1D=SYSTEM")
endif()
if("svt" IN_LIST FEATURES)
    list(APPEND FEATURE_OPTIONS "-DAVIF_CODEC_SVT=SYSTEM")
endif()

vcpkg_find_acquire_program(PKGCONFIG)

vcpkg_cmake_configure(
    SOURCE_PATH "${SOURCE_PATH}"
    OPTIONS
        ${FEATURE_OPTIONS}
        "-DPKG_CONFIG_EXECUTABLE=${PKGCONFIG}"
)
vcpkg_cmake_install()
vcpkg_copy_pdbs()
vcpkg_fixup_pkgconfig()
vcpkg_cmake_config_fixup(CONFIG_PATH lib/cmake/${PORT})

file(REMOVE_RECURSE "${CURRENT_PACKAGES_DIR}/debug/include"
                    "${CURRENT_PACKAGES_DIR}/debug/share")

vcpkg_install_copyright(FILE_LIST "${SOURCE_PATH}/LICENSE")
