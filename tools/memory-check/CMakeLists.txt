# The memory check tool (docs/milestones/M18.5-memory.md, 量測工具). The
# options and the report are in a library, so that tests/tools/
# test_MemoryCheck.cpp can check them; the scenarios run the program's own
# window.
qt_add_library(tsuzuku_memory_check STATIC
    MemoryCheck.cpp
    MemoryCheck.h
)
target_include_directories(tsuzuku_memory_check PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(tsuzuku_memory_check PUBLIC Qt6::Core)
tsuzuku_enable_warnings(tsuzuku_memory_check)

qt_add_executable(tsuzuku-memory-check
    main.cpp
    ProcessMemory.cpp
    ProcessMemory.h
    Runner.cpp
    Runner.h
)
target_link_libraries(tsuzuku-memory-check PRIVATE tsuzuku_memory_check tsuzuku_ui)
tsuzuku_enable_warnings(tsuzuku-memory-check)
tsuzuku_copy_runtime_dlls(tsuzuku-memory-check)
