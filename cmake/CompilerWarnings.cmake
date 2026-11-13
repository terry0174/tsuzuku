# Strict warnings for the project's own targets. Headers included with angle
# brackets (Qt and the vcpkg libraries) count as external and are not checked,
# so every warning that remains comes from our code and fails the build.
function(tsuzuku_enable_warnings target)
    if(MSVC)
        target_compile_options(${target} PRIVATE
            /W4 /WX
            /external:anglebrackets /external:W0
        )
    else()
        # GCC and Clang settings are decided together with CI (M2).
        target_compile_options(${target} PRIVATE -Wall -Wextra)
    endif()
endfunction()
