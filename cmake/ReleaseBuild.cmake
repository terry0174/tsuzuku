# What the release build adds to CMake's RelWithDebInfo, the build type of
# every release preset (docs/milestones/M32-performance-settings.md, 設計重點
# 7). Debug builds are left as they are, and so is the fuzz build, which sets
# its own (AddressSanitizer and libFuzzer's coverage).
if(TSUZUKU_BUILD_FUZZERS)
    return()
endif()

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
endif()
