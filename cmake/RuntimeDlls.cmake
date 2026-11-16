# Copies the vcpkg DLLs next to an executable, so that it runs from the build
# folder.
#
# This replaces vcpkg's own step (VCPKG_APPLOCAL_DEPS, turned off in the top
# CMakeLists.txt): it runs "vcpkg z-applocal" after every link, and when Ninja
# runs several of them at once, the console is left switched to UTF-8. MSVC
# then prints its /showIncludes lines in UTF-8 instead of the system code page,
# Ninja no longer recognizes them, and the header dependencies of the objects
# compiled afterwards are lost. "cmake -E copy_if_different" does not touch the
# console.
#
# Each folder gets one copy step, which its executables depend on: executables
# linked at the same time used to copy the same DLLs over each other, and the
# copy failed now and then.

# The folder an executable is built into (single-configuration generators,
# such as Ninja), known when configuring.
function(tsuzuku_runtime_folder target out_var)
    get_target_property(folder ${target} RUNTIME_OUTPUT_DIRECTORY)
    if(NOT folder)
        if(CMAKE_RUNTIME_OUTPUT_DIRECTORY)
            set(folder "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}")
        else()
            set(folder "${CMAKE_CURRENT_BINARY_DIR}")
        endif()
    endif()
    set(${out_var} "${folder}" PARENT_SCOPE)
endfunction()

function(tsuzuku_copy_runtime_dlls target)
    if(NOT WIN32 OR NOT DEFINED VCPKG_INSTALLED_DIR)
        return()
    endif()
    set(triplet_dir "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}")
    file(GLOB release_dlls "${triplet_dir}/bin/*.dll")
    file(GLOB debug_dlls "${triplet_dir}/debug/bin/*.dll")
    if(NOT release_dlls AND NOT debug_dlls)
        return()  # static triplets have no DLLs to copy
    endif()
    # Release-only triplets (CI, vcpkg-triplets/) have no debug folder: a Debug
    # build then uses the release DLLs. With any other triplet, missing debug
    # DLLs mean a broken installation, and the copy fails instead.
    if(NOT EXISTS "${triplet_dir}/debug")
        set(debug_dlls ${release_dlls})
    endif()
    tsuzuku_runtime_folder(${target} folder)
    string(MD5 key "${folder}")
    string(SUBSTRING "${key}" 0 12 key)
    set(copy_target tsuzuku_runtime_dlls_${key})
    if(NOT TARGET ${copy_target})
        add_custom_target(${copy_target}
            COMMAND "${CMAKE_COMMAND}" -E make_directory "${folder}"
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different
                    "$<IF:$<CONFIG:Debug>,${debug_dlls},${release_dlls}>"
                    "${folder}"
            COMMAND_EXPAND_LISTS
            VERBATIM
        )
    endif()
    add_dependencies(${target} ${copy_target})
endfunction()
