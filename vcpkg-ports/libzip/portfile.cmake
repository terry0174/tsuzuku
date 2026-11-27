# Overlay of the upstream libzip port: microsoft/vcpkg ports/libzip at commit
# 177e8175121536d414f405ed8b3099b325a42638 (MIT License, see LICENSE-vcpkg.txt),
# which has libzip 1.11.4; the port is the same at 9fa95bf687fa6ae7f2da0673a8067e5fc1515c27,
# the baseline since M18.4. Changes (docs/milestones/M9-zip-cbz.md):
# - libzip 1.12.1: it adds the LIMIT_LZMA_WINDOW option, and fixes advisory
#   GHSA-m3wq-j48p-jxwh (archives with crafted names open in quadratic time).
# - LIMIT_LZMA_WINDOW=257 MiB: without it, liblzma allocates whatever window
#   an entry's header asks for, up to 4 GiB (found by fuzz_zip). Valid
#   archives use 256 MiB at most (7-Zip 26's largest preset, Ultra); the
#   limit is on all of the decoder, a little more than the window
#   (docs/milestones/M17-rar-7z.md, 待確認問題 9; 256 MiB until then).
# - The patches rebased onto 1.12.1: config-vars.diff is upstream now; of
#   dependencies.diff only the Findzstd.cmake part is left (Mbed TLS support
#   is gone in 1.12); use-requires.patch is unchanged in what it does.
# - BUILD_OSSFUZZ=OFF: libzip's own fuzz programs, which nothing here uses.
# Remove this overlay once the vcpkg port has libzip 1.12 or later; the
# window limit then has to be set some other way (a triplet, for example).

vcpkg_from_github(
    OUT_SOURCE_PATH SOURCE_PATH
    REPO nih-at/libzip
    REF "v${VERSION}"
    SHA512 969bba06798e1af54e87310d8a47596e01ff79a9e3203fee445d132b0391560825791ac713431f0eb50c38755969c11306babd8eac068575fbc295c2f5365144
    HEAD_REF master
    PATCHES
        dependencies.diff
        use-requires.patch
)
file(REMOVE "${SOURCE_PATH}/cmake/Findzstd.cmake")

# By default options, find_package is called and capabilities are subject to the result.
# However, AES support backends are alternatives, and tried in order. The port shouldn't
# offer dependendencies, but now they are here. Let opt-in features override defaults.
if("openssl" IN_LIST FEATURES)
    message(STATUS "Selecting the openssl AES backend.")
    list(REMOVE_ITEM FEATURES default-aes)
elseif("default-aes" IN_LIST FEATURES)
    message(STATUS "Selecting the system AES backend.")
endif()
vcpkg_check_features(
    OUT_FEATURE_OPTIONS FEATURE_OPTIONS
    FEATURES
        # compression
        bzip2           VCPKG_LOCK_FIND_PACKAGE_BZip2
        liblzma         VCPKG_LOCK_FIND_PACKAGE_LibLZMA
        zstd            VCPKG_LOCK_FIND_PACKAGE_zstd
        # AES
        default-aes     ENABLE_COMMONCRYPTO
        default-aes     ENABLE_WINDOWS_CRYPTO
        openssl         ENABLE_OPENSSL
        openssl         VCPKG_LOCK_FIND_PACKAGE_OpenSSL
)

vcpkg_cmake_configure(
    SOURCE_PATH "${SOURCE_PATH}"
    OPTIONS
        ${FEATURE_OPTIONS}
        -DBUILD_DOC=OFF
        -DBUILD_EXAMPLES=OFF
        -DBUILD_OSSFUZZ=OFF
        -DBUILD_REGRESS=OFF
        -DBUILD_TOOLS=OFF
        -DENABLE_GNUTLS=OFF
        -DLIMIT_LZMA_WINDOW=269484032
    MAYBE_UNUSED_VARIABLES
        VCPKG_LOCK_FIND_PACKAGE_OpenSSL
        LIMIT_LZMA_WINDOW
)

vcpkg_cmake_install()
vcpkg_copy_pdbs()
vcpkg_cmake_config_fixup(CONFIG_PATH "lib/cmake/libzip")
vcpkg_fixup_pkgconfig()

file(REMOVE_RECURSE "${CURRENT_PACKAGES_DIR}/debug/include")
file(REMOVE_RECURSE "${CURRENT_PACKAGES_DIR}/debug/share")

vcpkg_install_copyright(FILE_LIST "${SOURCE_PATH}/LICENSE")
