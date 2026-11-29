# Tools (docs/milestones/M4-image-decoding.md, M18.5-memory.md,
# M19.5-quality.md, M20-packaging-release.md). They are built into the same folder as tsuzuku, so they
# use the Qt DLLs deployed there.
add_subdirectory(decode-check)
add_subdirectory(make-icons)
add_subdirectory(make-notices)
add_subdirectory(make-test-images)
add_subdirectory(memory-check)
add_subdirectory(viewer-bench)
