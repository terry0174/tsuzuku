#!/bin/bash
# Runs every test built with AddressSanitizer, LeakSanitizer and
# UndefinedBehaviorSanitizer (docs/BUILD.md, "記憶體錯誤與洩漏"; docs/
# milestones/M19.5-quality.md): a memory error or undefined behaviour stops
# the test with its stack, a leak at the end of a test executable fails it.
# Leaks wholly inside other libraries (Qt, fontconfig) are suppressed in
# tests/lsan-suppressions.txt; ours are fixed.
#
#   scripts/asan.sh [preset]
#
# The preset names a configure, build and test preset with the sanitizers
# (the hidden "asan" preset of CMakePresets.json): dev-asan, which
# scripts/wsl-setup.sh writes, by default; ci-linux-asan in CI.
set -euo pipefail

PRESET="${1:-dev-asan}"

cd "$(dirname "$0")/.."
BUILD="build/$PRESET"
if [ ! -f "$BUILD/build.ninja" ]; then
    cmake --preset "$PRESET"
fi
cmake --build --preset "$PRESET"

export ASAN_OPTIONS="detect_leaks=1:detect_stack_use_after_return=1:check_initialization_order=1:strict_init_order=1"
export LSAN_OPTIONS="suppressions=$PWD/tests/lsan-suppressions.txt:print_suppressions=0"
export UBSAN_OPTIONS="print_stacktrace=1:halt_on_error=1"
ctest --preset "$PRESET"
