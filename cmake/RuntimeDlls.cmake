# Copies the vcpkg DLLs next to an executable after it is linked, so that it
# runs from the build folder.
#
# This replaces vcpkg's own step (VCPKG_APPLOCAL_DEPS, turned off in the top
# CMakeLists.txt): it runs "vcpkg z-applocal" after every link, and when Ninja
# runs several of them at once, the console is left switched to UTF-8. MSVC
# then prints its /showIncludes lines in UTF-8 instead of the system code page,
# Ninja no longer recognizes them, and the header dependencies of the objects
# compiled afterwards are lost. "cmake -E copy_if_different" does not touch the
# console.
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
    add_custom_command(TARGET ${target} POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different
                "$<IF:$<CONFIG:Debug>,${debug_dlls},${release_dlls}>"
                "$<TARGET_FILE_DIR:${target}>"
        COMMAND_EXPAND_LISTS
        VERBATIM
    )
endfunction()
