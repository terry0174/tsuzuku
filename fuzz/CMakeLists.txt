# Fuzz targets (docs/milestones/M4-image-decoding.md, 模糊測試; docs/BUILD.md):
# libFuzzer and AddressSanitizer, with the test image set as the seed corpus.
# Built with -DTSUZUKU_BUILD_FUZZERS=ON, which also instruments the code under
# test (see the top-level CMakeLists.txt); the program itself is not built.

# tsuzuku_add_fuzzer(<name> SOURCES <files...> [FORMAT <ImageFormat value>])
function(tsuzuku_add_fuzzer name)
    cmake_parse_arguments(PARSE_ARGV 1 arg "" "FORMAT" "SOURCES")
    add_executable(${name} ${arg_SOURCES} FuzzSupport.h)
    target_link_libraries(${name} PRIVATE tsuzuku_core)
    if(arg_FORMAT)
        target_compile_definitions(${name} PRIVATE TSUZUKU_FUZZ_FORMAT=${arg_FORMAT})
    endif()
    if(MSVC)
        target_compile_options(${name} PRIVATE /fsanitize=fuzzer)
    else()
        target_compile_options(${name} PRIVATE -fsanitize=fuzzer)
        target_link_options(${name} PRIVATE -fsanitize=fuzzer)
    endif()
    tsuzuku_enable_warnings(${name})
    tsuzuku_copy_runtime_dlls(${name})
    set_property(GLOBAL APPEND PROPERTY TSUZUKU_FUZZERS ${name})
endfunction()

# Small parsers of untrusted data: format sniffing, EXIF, GIF/BMP/TIFF structure.
tsuzuku_add_fuzzer(fuzz_parsers SOURCES ParsersFuzzer.cpp)

# ZIP archives: the index, the names' encoding and the entries.
tsuzuku_add_fuzzer(fuzz_zip SOURCES ArchiveFuzzer.cpp)

# RAR, 7z and TAR archives (libarchive): the same.
tsuzuku_add_fuzzer(fuzz_libarchive SOURCES LibarchiveFuzzer.cpp)

# One target per decoder, each with its own corpus.
foreach(format IN ITEMS Jpeg Png WebP Avif JpegXl Gif Bmp Tiff)
    string(TOLOWER "${format}" lower)
    tsuzuku_add_fuzzer(fuzz_${lower} SOURCES DecoderFuzzer.cpp FORMAT ${format})
endforeach()

get_property(fuzzers GLOBAL PROPERTY TSUZUKU_FUZZERS)
add_custom_target(fuzzers DEPENDS ${fuzzers})

# MSVC: the AddressSanitizer runtime, from the compiler's folder, copied once
# into the targets' folder (they share one).
if(MSVC)
    get_filename_component(compiler_dir "${CMAKE_CXX_COMPILER}" DIRECTORY)
    tsuzuku_runtime_folder(fuzz_parsers folder)
    add_custom_target(fuzz_asan_runtime
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${folder}"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different
                "${compiler_dir}/clang_rt.asan_dynamic-x86_64.dll" "${folder}"
        VERBATIM
    )
    foreach(fuzzer IN LISTS fuzzers)
        add_dependencies(${fuzzer} fuzz_asan_runtime)
    endforeach()
endif()

# Windows: the Qt DLLs and image plugins (GIF, TIFF) next to the targets, as
# tsuzuku.exe gets them in the other builds.
if(WIN32)
    add_custom_target(fuzz_deploy_qt ALL
        COMMAND Qt6::windeployqt --no-translations --no-compiler-runtime
                "$<TARGET_FILE:fuzz_parsers>"
        VERBATIM
    )
    add_dependencies(fuzzers fuzz_deploy_qt)
endif()
