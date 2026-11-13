# Strict warnings for the project's own targets: any warning fails the build,
# on every platform. Third-party headers are not checked: with MSVC, headers
# included with angle brackets (Qt, the vcpkg libraries) count as external;
# GCC and Clang get the include folders of imported targets as system folders.
function(tsuzuku_enable_warnings target)
    if(MSVC)
        target_compile_options(${target} PRIVATE
            /W4 /WX
            /external:anglebrackets /external:W0
        )
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic -Werror)
    endif()
endfunction()
