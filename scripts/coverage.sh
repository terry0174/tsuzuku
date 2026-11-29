#!/bin/bash
# Measures how much of src/ the tests run (docs/BUILD.md, "測試覆蓋率";
# docs/milestones/M19.5-quality.md): builds with GCC's --coverage, runs every
# test, and reports with gcovr: the lines and functions of each file on
# stdout, and an HTML report with every file's lines in
# build/<preset>/coverage/index.html. Fails when a test fails or when the
# line coverage of src/ is under 80 %.
#
#   scripts/coverage.sh [preset]
#
# The preset names a configure, build and test preset with the coverage flags
# (the hidden "coverage" preset of CMakePresets.json): dev-coverage, which
# scripts/wsl-setup.sh writes, by default; ci-linux-coverage in CI.
set -euo pipefail

PRESET="${1:-dev-coverage}"
MINIMUM=80

cd "$(dirname "$0")/.."
BUILD="build/$PRESET"
if [ ! -f "$BUILD/build.ninja" ]; then
    cmake --preset "$PRESET"
fi
cmake --build --preset "$PRESET"
# The counts of an earlier run would add up.
find "$BUILD" -name '*.gcda' -delete
ctest --preset "$PRESET"

mkdir -p "$BUILD/coverage"
# The counts of this build only; the files of src/ only (not the tests, the
# tools, nor what the build makes, such as moc's).
status=0
gcovr --root . --filter 'src/' -j "$(nproc)" \
    --txt --print-summary \
    --html-details "$BUILD/coverage/index.html" --html-title "Tsuzuku: test coverage" \
    --fail-under-line "$MINIMUM" \
    "$BUILD" || status=$?
echo "Report: $BUILD/coverage/index.html"
if [ "$status" -eq 2 ]; then
    echo "The line coverage is under $MINIMUM %." >&2
fi
exit "$status"
