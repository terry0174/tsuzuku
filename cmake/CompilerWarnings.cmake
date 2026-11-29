# Strict warnings for the project's own targets: any warning fails the build,
# on every platform, unless TSUZUKU_WARNINGS_AS_ERRORS is off (a compiler
# newer than CI's may warn about what ours accept; M20). Third-party headers
# are not checked: with MSVC, headers included with angle brackets (Qt, the
# vcpkg libraries) count as external; GCC and Clang get the include folders of
# imported targets as system folders.
function(tsuzuku_enable_warnings target)
    if(MSVC)
        target_compile_options(${target} PRIVATE
            /W4
            /external:anglebrackets /external:W0
            $<$<BOOL:${TSUZUKU_WARNINGS_AS_ERRORS}>:/WX>
        )
    else()
        target_compile_options(${target} PRIVATE
            -Wall -Wextra -Wpedantic
            $<$<BOOL:${TSUZUKU_WARNINGS_AS_ERRORS}>:-Werror>
        )
    endif()
endfunction()
