# What the release build adds to CMake's build types (docs/milestones/
# M32-performance-settings.md, 設計重點 7): to RelWithDebInfo, the build type
# of every release preset; and the exploit mitigations to every build but
# Debug, which the packaging scripts check (scripts/check-mitigations.ps1,
# scripts/package-linux.sh). Debug builds are left as they are, and so is the
# fuzz build, which sets its own (AddressSanitizer and libFuzzer's coverage).
if(TSUZUKU_BUILD_FUZZERS)
    return()
endif()

set(tsuzuku_not_debug "$<NOT:$<CONFIG:Debug>>")

if(MSVC)
    # Inlines what the compiler sees fit (/Ob2) instead of only what is
    # marked inline (RelWithDebInfo's /Ob1). Only that flag is replaced: /Zi
    # stays, which puts the program's symbols in the PDB for the crash dumps.
    string(REPLACE "/Ob1" "/Ob2" CMAKE_CXX_FLAGS_RELWITHDEBINFO "${CMAKE_CXX_FLAGS_RELWITHDEBINFO}")
    # Linked once, not incrementally; the functions no one calls dropped
    # (/OPT:REF) and identical ones folded (/OPT:ICF): smaller programs. A
    # crash dump's call stack may then name a folded function by the name of
    # the one kept.
    foreach(type EXE SHARED MODULE)
        string(REGEX REPLACE "/INCREMENTAL(:[A-Za-z]+)?" "" CMAKE_${type}_LINKER_FLAGS_RELWITHDEBINFO
                             "${CMAKE_${type}_LINKER_FLAGS_RELWITHDEBINFO}")
        string(APPEND CMAKE_${type}_LINKER_FLAGS_RELWITHDEBINFO " /INCREMENTAL:NO /OPT:REF /OPT:ICF")
    endforeach()
    # Control Flow Guard: a call through a pointer goes only to a function
    # that may be called so; the libraries are built with it too
    # (vcpkg-triplets/, and Qt's own). Compatible with the hardware shadow
    # stack (CET), which Windows uses where the processor has one. Windows
    # turns both on for a process only when its program is marked.
    add_compile_options("$<${tsuzuku_not_debug}:/guard:cf>")
    add_link_options("$<${tsuzuku_not_debug}:/guard:cf>" "$<${tsuzuku_not_debug}:/CETCOMPAT>")
elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    # The protections the distributions turn on by default, stated, so that
    # the release does not depend on the compiler's defaults (CI builds it on
    # Ubuntu 22.04): the stack protector, the checked buffer functions
    # (_FORTIFY_SOURCE: undefined first, as a compiler that defines it already
    # would warn of the new value; level 3, which glibc takes as 2 with a
    # compiler that cannot do 3, so never below a distribution's default:
    # Ubuntu 24.04 and Fedora have 3), stack clash protection and, on x86,
    # control-flow protection; the relocations read-only once loaded (full
    # RELRO). The libraries linked in are built with the compiler's defaults.
    add_compile_options("$<${tsuzuku_not_debug}:-fstack-protector-strong>"
                        "$<${tsuzuku_not_debug}:-U_FORTIFY_SOURCE>"
                        "$<${tsuzuku_not_debug}:-D_FORTIFY_SOURCE=3>"
                        "$<${tsuzuku_not_debug}:-fstack-clash-protection>")
    if(CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|AMD64")
        add_compile_options("$<${tsuzuku_not_debug}:-fcf-protection>")
    endif()
    add_link_options("$<${tsuzuku_not_debug}:LINKER:-z,relro,-z,now>")
    # A position-independent program (ASLR), in every build: the
    # distributions' default anyway.
    set(CMAKE_POSITION_INDEPENDENT_CODE ON)
    include(CheckPIESupported)
    check_pie_supported()
endif()
