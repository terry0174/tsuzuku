# Overlay of the upstream libarchive port: microsoft/vcpkg ports/libarchive at
# commit 177e8175121536d414f405ed8b3099b325a42638 (MIT License, see
# LICENSE-vcpkg.txt), which has libarchive 3.8.9; the port is the same at
# 9fa95bf687fa6ae7f2da0673a8067e5fc1515c27, the baseline since M18.4.
# Changes:
# - libarchive 3.8.11 (docs/milestones/M18.4-dependency-update.md, 待確認問題
#   4): 3.8.10 and 3.8.11 fix many bugs of the RAR, RAR 5, 7z and ISO
#   readers (no CVE assigned). fix-deps.patch rebased onto it: five lines
#   (the private libraries of the pkg-config file) moved with the code
#   around them; fix-buildsystem.patch and limit-dictionary.patch apply as
#   they were. ENABLE_BSDXML=OFF: 3.8.11's new option for another XML
#   library, which only xar would use, as EXPAT is off. ENABLE_MD, its new
#   option for libmd, is left as the port has it: with crypto off,
#   LIBMD_FOUND=FALSE skips the lookup (as with 3.8.9).
# - limit-dictionary.patch: 7z's LZMA and LZMA2 dictionaries and PPMd memory,
#   and the xz and lzma filters' dictionaries, at most 256 MiB, 7-Zip's
#   largest preset (Ultra). Without it, libarchive allocates whatever an
#   archive's header asks for, up to 4 GiB, and keeps it while the archive is
#   read (as libzip did, vcpkg-ports/libzip).
# - check-stored-crc.patch (docs/milestones/M22-critical-fixes.md): the CRC
#   of a RAR or RAR 5 entry stored without compression checked at the end of
#   its data, as that of a compressed one is. Without it, a damaged stored
#   entry is read without an error (libarchive 3.8.11 and its master branch
#   on 2026-12-02).
# - limit-7z-header.patch (docs/milestones/M22-critical-fixes.md): 7z's
#   counts of entries, folders and streams at most 100,000, as many as the
#   program reads, and its header at most 64 MiB, as stored or once decoded.
#   Without it, the header's tables and blocks are allocated as large as it
#   says, before the program can refuse it.
# Remove a patch once libarchive does the same itself (limit-dictionary.patch:
# or another way to limit them is found), and the overlay with the last one.

vcpkg_from_github(
    OUT_SOURCE_PATH SOURCE_PATH
    REPO libarchive/libarchive
    REF "v${VERSION}"
    SHA512 6dba1d8899865304dc848b1ed43cfd2ee0d546084e6bb9ab1d6f693b048e54886e7323e92f19e164ef183afc785f7696c4010b81e63fe951ea9f07a267079d2f
    HEAD_REF master
    PATCHES
        fix-buildsystem.patch
        fix-deps.patch
        limit-dictionary.patch
        check-stored-crc.patch
        limit-7z-header.patch
)

if("xar" IN_LIST FEATURES)
    # Cf. https://github.com/libarchive/libarchive/pull/2388:
    # xmllite is available since Windows XP, but mingw-w64 added it with delay.
    if(VCPKG_TARGET_IS_WINDOWS AND NOT VCPKG_TARGET_IS_MINGW)
        list(APPEND FEATURES "xar/xmllite")
    else()
        list(APPEND FEATURES "xar/libxml2")
    endif()
endif()
vcpkg_check_features(OUT_FEATURE_OPTIONS FEATURE_OPTIONS
    FEATURES
        bzip2   ENABLE_BZip2
        bzip2   CMAKE_REQUIRE_FIND_PACKAGE_BZip2
        lz4     ENABLE_LZ4
        lz4     CMAKE_REQUIRE_FIND_PACKAGE_lz4
        lzma    ENABLE_LZMA
        lzma    CMAKE_REQUIRE_FIND_PACKAGE_LibLZMA
        lzo     ENABLE_LZO
        zstd    ENABLE_ZSTD
        xar/libxml2  ENABLE_LIBXML2
        xar/libxml2  CMAKE_REQUIRE_FIND_PACKAGE_LibXml2
        xar/xmllite  ENABLE_WIN32_XMLLITE
        xar/xmllite  HAVE_XMLLITE_H
)
# Default crypto backend is OpenSSL, but it is ignored for DARWIN
set(WRAPPER_ENABLE_OPENSSL OFF)
if(NOT "crypto" IN_LIST FEATURES)
    list(APPEND FEATURE_OPTIONS
        -DLIBMD_FOUND=FALSE
        -DENABLE_OPENSSL=OFF
    )
elseif(VCPKG_TARGET_IS_OSX)
    list(APPEND FEATURE_OPTIONS
        -DENABLE_MBEDTLS=ON
        -DENABLE_OPENSSL=OFF
        -DCMAKE_REQUIRE_FIND_PACKAGE_MbedTLS=ON
    )
else()
    set(WRAPPER_ENABLE_OPENSSL ON)
    list(APPEND FEATURE_OPTIONS
        -DCMAKE_REQUIRE_FIND_PACKAGE_OpenSSL=ON
    )
endif()

# archive_random.c and archive_util.c always call BCrypt* on Windows, bcrypt must be linked.
# ref. https://github.com/libarchive/libarchive/issues/3375
if(VCPKG_TARGET_IS_WINDOWS)
    set(ENABLE_CNG ON)
else()
    set(ENABLE_CNG OFF)
endif()

vcpkg_cmake_configure(
    SOURCE_PATH "${SOURCE_PATH}"
    OPTIONS
        ${FEATURE_OPTIONS}
        -DENABLE_ZLIB=ON
        -DZLIB_WINAPI=OFF
        -DENABLE_PCREPOSIX=OFF
        -DPOSIX_REGEX_LIB=NONE
        -DENABLE_MBEDTLS=OFF
        -DENABLE_NETTLE=OFF
        -DENABLE_EXPAT=OFF
        -DENABLE_BSDXML=OFF
        -DENABLE_LibGCC=OFF
        -DENABLE_CNG=${ENABLE_CNG}
        -DENABLE_UNZIP=OFF
        -DENABLE_TAR=OFF
        -DENABLE_CPIO=OFF
        -DENABLE_CAT=OFF
        -DENABLE_XATTR=OFF
        -DENABLE_ACL=OFF
        -DENABLE_ICONV=OFF
        -DENABLE_LIBB2=OFF
        -DENABLE_TEST=OFF
        -DENABLE_WERROR=OFF
    MAYBE_UNUSED_VARIABLES
        CMAKE_REQUIRE_FIND_PACKAGE_BZip2
        CMAKE_REQUIRE_FIND_PACKAGE_LibLZMA
        CMAKE_REQUIRE_FIND_PACKAGE_LibXml2
        CMAKE_REQUIRE_FIND_PACKAGE_lz4
        ENABLE_LibGCC
        HAVE_XMLLITE_H
        ZLIB_WINAPI
)

vcpkg_cmake_install()

vcpkg_fixup_pkgconfig()

vcpkg_copy_pdbs()

configure_file("${CMAKE_CURRENT_LIST_DIR}/vcpkg-cmake-wrapper.cmake.in" "${CURRENT_PACKAGES_DIR}/share/${PORT}/vcpkg-cmake-wrapper.cmake" @ONLY)

file(REMOVE_RECURSE
      "${CURRENT_PACKAGES_DIR}/debug/include"
      "${CURRENT_PACKAGES_DIR}/debug/share"
      "${CURRENT_PACKAGES_DIR}/share/man"
)

foreach(header "include/archive.h" "include/archive_entry.h")
    vcpkg_replace_string("${CURRENT_PACKAGES_DIR}/${header}" "(!defined LIBARCHIVE_STATIC)" "0")
endforeach()

file(INSTALL "${CURRENT_PORT_DIR}/usage" DESTINATION "${CURRENT_PACKAGES_DIR}/share/${PORT}")
vcpkg_install_copyright(FILE_LIST
    "${SOURCE_PATH}/COPYING"
    "${SOURCE_PATH}/libarchive/archive_blake2.h"
)
