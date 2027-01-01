#!/bin/bash
# Makes the Linux package of Tsuzuku, an AppImage, from a release build
# (docs/milestones/M20-packaging-release.md):
#  1. "cmake --install" into an AppDir (cmake/Install.cmake);
#  2. linuxdeploy and its Qt plugin add Qt, with Wayland and GNOME's window
#     frame, and the libraries the program needs that a system may lack;
#  3. the third-party notices: Qt, vcpkg's ports, third_party/, the ICU of Qt
#     and the system libraries added (their Debian copyright files);
#  4. appimagetool makes the AppImage with the static runtime: the system
#     needs no libfuse2;
#  5. checks what it holds, and opens pictures with it on a virtual X server.
# The program's debug information goes into tsuzuku.debug, kept with the
# release in an archive of its own; the AppImage's program is without it.
# The tools are downloaded once into ~/.cache/tsuzuku-appimage-tools at the
# versions below, and checked against their SHA-256.
#
#   bash scripts/package-linux.sh <release build folder> [output folder]
# Writes to <build folder>/package/<time>, or to the output folder, which must
# not exist yet (CI). MAX_GLIBC=2.35 makes it fail when the program or a
# library added needs a newer glibc than that (CI on Ubuntu 22.04).

set -euo pipefail

fail() {
    echo "error: $*" >&2
    exit 1
}

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD="$(cd "${1:?usage: package-linux.sh <release build folder> [output folder]}" && pwd)"
OUT="${2:-$BUILD/package/$(date +%Y%m%d-%H%M%S)}"
APP_ID="io.github.terry0174.Tsuzuku"
TOOLS="$HOME/.cache/tsuzuku-appimage-tools"

[ ! -e "$OUT" ] || fail "$OUT is there already"
INFO="$BUILD/package-info.json"
[ -f "$INFO" ] || fail "$INFO is missing: configure the build with the tools (TSUZUKU_BUILD_TOOLS)"
info() {
    python3 -c 'import json, sys; print(json.load(open(sys.argv[1]))[sys.argv[2]])' "$INFO" "$1"
}
VERSION="$(info version)"
QT_PREFIX="$(info qt_prefix)"
QT_VERSION="$(info qt_version)"
VCPKG_INSTALLED="$(info vcpkg_installed)"
MAKE_NOTICES="$(info make_notices)"
[ "$(info build_type)" != Debug ] || fail "$BUILD is a Debug build: package a release build (dev-release, ci-linux)"

# A tool: downloaded once, checked every time.
download() {
    local file="$TOOLS/$1" url="$2" sha256="$3"
    if [ ! -f "$file" ] || ! echo "$sha256  $file" | sha256sum --check --status; then
        curl -sSfL --retry 3 -o "$file.part" "$url"
        echo "$sha256  $file.part" | sha256sum --check --status || fail "$1 is not the download expected (SHA-256)"
        mv "$file.part" "$file"
    fi
    chmod +x "$file"
}
mkdir -p "$TOOLS"
download linuxdeploy-x86_64.AppImage \
    https://github.com/linuxdeploy/linuxdeploy/releases/download/1-alpha-20251107-1/linuxdeploy-x86_64.AppImage \
    c20cd71e3a4e3b80c3483cef793cda3f4e990aca14014d23c544ca3ce1270b4d
download linuxdeploy-plugin-qt-x86_64.AppImage \
    https://github.com/linuxdeploy/linuxdeploy-plugin-qt/releases/download/1-alpha-20250213-1/linuxdeploy-plugin-qt-x86_64.AppImage \
    15106be885c1c48a021198e7e1e9a48ce9d02a86dd0a1848f00bdbf3c1c92724
download appimagetool-x86_64.AppImage \
    https://github.com/AppImage/appimagetool/releases/download/1.9.1/appimagetool-x86_64.AppImage \
    ed4ce84f0d9caff66f50bcca6ff6f35aae54ce8135408b3fa33abfc3cb384eb0
download runtime-x86_64 \
    https://github.com/AppImage/type2-runtime/releases/download/20251108/runtime-x86_64 \
    2fca8b443c92510f1483a883f60061ad09b46b978b2631c807cd873a47ec260d
# The tools are AppImages themselves: run without FUSE (containers, WSL).
export APPIMAGE_EXTRACT_AND_RUN=1
# linuxdeploy finds its Qt plugin on PATH.
export PATH="$TOOLS:$PATH"

APPDIR="$OUT/AppDir"
mkdir -p "$OUT"

echo "== Installing into $APPDIR"
cmake --install "$BUILD" --prefix "$APPDIR/usr"

echo "== Splitting the debug information"
# Into tsuzuku.debug, to read the crash reports of this build (docs/BUILD.md,
# 分析當機的傾印檔); the program keeps a link to it (and its build ID).
objcopy --only-keep-debug "$APPDIR/usr/bin/tsuzuku" "$OUT/tsuzuku.debug"
objcopy --strip-debug --strip-unneeded "$APPDIR/usr/bin/tsuzuku"
objcopy --add-gnu-debuglink="$OUT/tsuzuku.debug" "$APPDIR/usr/bin/tsuzuku"
# Checked: the symbols find main() in its source.
main_address="$(nm "$OUT/tsuzuku.debug" | awk '$3 == "main" { print $1 }')"
[ -n "$main_address" ] || fail "no main() in tsuzuku.debug"
addr2line -e "$OUT/tsuzuku.debug" "0x$main_address" | grep -q 'src/main\.cpp:[0-9]' ||
    fail "tsuzuku.debug does not lead to the source"
SYMBOLS="$OUT/Tsuzuku-$VERSION-x86_64-symbols.tar.xz"
tar -C "$OUT" -cJf "$SYMBOLS" tsuzuku.debug

echo "== Adding Qt and the libraries (linuxdeploy)"
# This build's Qt, with Wayland's platform plugin besides X11's (one plugin,
# libqwayland.so, since Qt 6.10).
export QMAKE="$QT_PREFIX/bin/qmake"
export LD_LIBRARY_PATH="$QT_PREFIX/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
export EXTRA_PLATFORM_PLUGINS="libqwayland.so"
linuxdeploy-x86_64.AppImage --appdir "$APPDIR" --plugin qt \
    --executable "$APPDIR/usr/bin/tsuzuku" \
    --desktop-file "$APPDIR/usr/share/applications/$APP_ID.desktop" \
    --icon-file "$APPDIR/usr/share/icons/hicolor/scalable/apps/$APP_ID.svg"
# Wayland's shells, its window frames (GNOME's, docs/milestones/
# M19-linux-cross-platform.md, 決定 17; the program's own is there already,
# cmake/Install.cmake) and its graphics, with what they need.
wayland_added=()
for dir in wayland-shell-integration wayland-decoration-client wayland-graphics-integration-client; do
    mkdir -p "$APPDIR/usr/plugins/$dir"
    for plugin in "$QT_PREFIX/plugins/$dir"/*.so; do
        if [ ! -e "$APPDIR/usr/plugins/$dir/$(basename "$plugin")" ]; then
            cp "$plugin" "$APPDIR/usr/plugins/$dir/"
        fi
    done
    wayland_added+=(--deploy-deps-only "$APPDIR/usr/plugins/$dir")
done
linuxdeploy-x86_64.AppImage --appdir "$APPDIR" "${wayland_added[@]}"
# Not what the program has no use for (as on Windows): TLS and network
# information (M6-R3), touch input, the image formats besides GIF and TIFF
# (M31); Qt's translations other than zh-TW and zh-CN.
rm -rf "$APPDIR/usr/plugins/tls" "$APPDIR/usr/plugins/networkinformation" "$APPDIR/usr/plugins/generic"
for plugin in icns ico jpeg svg tga wbmp webp; do
    rm -f "$APPDIR/usr/plugins/imageformats/libq$plugin.so"
done
if [ -d "$APPDIR/usr/translations" ]; then
    find "$APPDIR/usr/translations" -type f ! -name '*_zh_TW.qm' ! -name '*_zh_CN.qm' -delete
fi
# Qt's own texts, which the program loads as qt_zh_TW or qt_zh_CN (core/Application.cpp),
# as windeployqt makes it on Windows: Qt Base's, the only module with texts
# the program shows.
mkdir -p "$APPDIR/usr/translations"
cp "$QT_PREFIX/translations/qtbase_zh_TW.qm" "$APPDIR/usr/translations/qt_zh_TW.qm"
cp "$QT_PREFIX/translations/qtbase_zh_CN.qm" "$APPDIR/usr/translations/qt_zh_CN.qm"
# The Qt plugin's start hook sets QT_QPA_PLATFORMTHEME=gtk2 on GNOME and Xfce,
# a theme Qt 6 does not have: without it Qt takes the desktop's own, with its
# dark or light colours (M19). Emptied, as AppRun runs it by name.
echo "# Emptied by scripts/package-linux.sh: it set Qt's platform theme to gtk2, which Qt 6 does not have." \
    > "$APPDIR/apprun-hooks/linuxdeploy-plugin-qt-hook.sh"

echo "== The third-party notices"
# ICU comes with Qt; the other libraries linuxdeploy added are the system's,
# with their Debian packages' copyright files.
python3 - "$APPDIR/usr/lib" "$QT_PREFIX/lib" "$ROOT/resources/licenses" > "$OUT/libraries.json" <<'PYTHON'
import json
import os
import re
import subprocess
import sys

lib_dir, qt_lib, licenses = sys.argv[1:4]
packages = {}
icu = None
for name in sorted(os.listdir(lib_dir)):
    if name.startswith("libQt6"):
        continue
    if name.startswith("libicu"):
        versions = [f for f in os.listdir(qt_lib) if re.fullmatch(r"libicuuc\.so\.\d+\.\d+", f)]
        if not versions:
            sys.exit("no ICU in " + qt_lib)
        icu = versions[0][len("libicuuc.so."):]
        continue
    owner = None
    for folder in ("/usr/lib/x86_64-linux-gnu", "/lib/x86_64-linux-gnu", "/usr/lib", "/lib"):
        path = os.path.join(folder, name)
        if os.path.exists(path):
            found = subprocess.run(["dpkg", "-S", path], capture_output=True, text=True)
            if found.returncode == 0:
                owner = found.stdout.split(":")[0].strip()
                break
    if owner is None:
        sys.exit("no Debian package has " + name)
    packages.setdefault(owner, []).append(name)
entries = []
if icu is not None:
    text = os.path.join(licenses, "ICU-%s.txt" % icu.split(".")[0])
    if not os.path.isfile(text):
        sys.exit("no license text of ICU %s (%s)" % (icu, text))
    entries.append({"name": "ICU", "version": icu, "license": "Unicode-DFS-2016 AND ICU", "file": text})
for package, names in sorted(packages.items()):
    version = subprocess.run(["dpkg-query", "-W", "-f=${Version}", package],
                             capture_output=True, text=True, check=True).stdout
    copyright = "/usr/share/doc/%s/copyright" % package
    if not os.path.isfile(copyright):
        sys.exit("no copyright file for " + package)
    entries.append({"name": "%s (%s)" % (package, ", ".join(names)), "version": version,
                    "license": "", "file": copyright})
json.dump(entries, sys.stdout, indent=2)
PYTHON
mkdir -p "$APPDIR/usr/share/doc/tsuzuku"
"$MAKE_NOTICES" --output "$APPDIR/usr/share/doc/tsuzuku/THIRD-PARTY-NOTICES.txt" \
    --vcpkg "$VCPKG_INSTALLED" \
    --qt-sbom "$QT_PREFIX/sbom" --qt-version "$QT_VERSION" \
    --licenses "$ROOT/resources/licenses" \
    --components "$ROOT/third_party/notices.json" \
    --components "$ROOT/third_party/notices-linux.json" --components "$OUT/libraries.json"

echo "== Checking the AppDir"
for file in usr/bin/tsuzuku usr/lib/libQt6Core.so.6 usr/lib/libQt6WaylandClient.so.6 \
    usr/plugins/platforms/libqxcb.so usr/plugins/platforms/libqwayland.so \
    usr/plugins/wayland-shell-integration/libxdg-shell.so \
    usr/plugins/wayland-decoration-client/libadwaita.so \
    usr/plugins/wayland-decoration-client/libtsuzuku.so \
    usr/plugins/imageformats/libqgif.so usr/plugins/imageformats/libqtiff.so \
    usr/plugins/iconengines/libqsvgicon.so \
    usr/plugins/platforminputcontexts/libcomposeplatforminputcontextplugin.so \
    usr/plugins/platforminputcontexts/libibusplatforminputcontextplugin.so \
    usr/lib/libxcb-cursor.so.0 usr/bin/qt.conf \
    usr/translations/qt_zh_TW.qm usr/translations/qt_zh_CN.qm \
    usr/share/doc/tsuzuku/LICENSE.txt usr/share/doc/tsuzuku/THIRD-PARTY-NOTICES.txt \
    "usr/share/applications/$APP_ID.desktop" "usr/share/icons/hicolor/scalable/apps/$APP_ID.svg"; do
    [ -e "$APPDIR/$file" ] || fail "missing in the AppImage: $file"
done
for file in usr/plugins/tls usr/plugins/networkinformation usr/plugins/generic \
    usr/plugins/imageformats/libqicns.so usr/plugins/imageformats/libqico.so usr/plugins/imageformats/libqjpeg.so usr/plugins/imageformats/libqsvg.so \
    usr/plugins/imageformats/libqtga.so usr/plugins/imageformats/libqwbmp.so usr/plugins/imageformats/libqwebp.so; do
    [ ! -e "$APPDIR/$file" ] || fail "should not be in the AppImage: $file"
done
! grep -rq "export QT_QPA_PLATFORMTHEME" "$APPDIR/apprun-hooks" || fail "a start hook still sets the platform theme"
# OpenGL through libGL.so.1, as Qt's libraries: GLVND's libOpenGL.so.0 is
# missing on some systems, and the AppImage does not bring it (CMakeLists.txt,
# OpenGL_GL_PREFERENCE).
if readelf -d "$APPDIR/usr/bin/tsuzuku" | grep -qE 'NEEDED.*\[lib(OpenGL|GLX)\.so'; then
    fail "the program needs libOpenGL.so.0 or libGLX.so.0"
fi
# Wayland's client library only for Wayland's plugins, which Qt loads on
# Wayland: the AppImage leaves it out (linuxdeploy's excludelist), so the
# program would not start on X11 without it (M22's review).
if readelf -d "$APPDIR/usr/bin/tsuzuku" | grep -qE 'NEEDED.*\[lib(wayland-client|Qt6WaylandClient)\.so'; then
    fail "the program needs Wayland's client libraries"
fi
# The exploit mitigations of the release (cmake/ReleaseBuild.cmake): the
# program position-independent (ASLR), its relocations read-only once loaded
# (full RELRO: GNU_RELRO and BIND_NOW), its stack not executable; and its own
# code compiled with the stack protector, the checked buffer functions,
# stack clash and control-flow protection. The flags are read from the
# build's commands: the symbols they bring are in the libraries linked in too.
program="$APPDIR/usr/bin/tsuzuku"
readelf -hW "$program" | grep -qE 'Type:[[:space:]]+DYN' || fail "the program is not position-independent (PIE)"
readelf -lW "$program" | grep -q 'GNU_RELRO' || fail "the program's relocations are not read-only (no RELRO)"
readelf -dW "$program" | grep -qE '\(BIND_NOW\)|\(FLAGS_1\).*[[:space:]]NOW' ||
    fail "the program binds its functions lazily (no BIND_NOW: link with -z now)"
readelf -lW "$program" | grep 'GNU_STACK' | grep -qv 'RWE' || fail "the program's stack is executable"
python3 - "$BUILD/compile_commands.json" "$ROOT/src/" <<'PY' || fail "the program's code is compiled without the protections"
import json, sys
need = ["-fstack-protector-strong", "-D_FORTIFY_SOURCE=3", "-fstack-clash-protection", "-fcf-protection"]
commands = [c for c in json.load(open(sys.argv[1])) if c["file"].startswith(sys.argv[2])]
if not commands:
    sys.exit("no commands for the program's code in " + sys.argv[1])
for command in commands:
    line = command.get("command") or " ".join(command["arguments"])
    missing = [flag for flag in need if flag not in line.split()]
    if missing:
        sys.exit(f"{command['file']}: {' '.join(missing)}")
PY

# The newest glibc anything in it needs: the oldest systems it runs on.
# objdump fails on the files that are not ELF: not an error here.
glibc="$( (find "$APPDIR/usr" -type f \( -name '*.so*' -o -path '*/bin/*' \) \
    -exec objdump -T {} + 2>/dev/null || true) | grep -o 'GLIBC_[0-9.]*' | sort -uV | tail -1 | cut -d_ -f2)"
[ -n "$glibc" ] || fail "found no glibc version in the AppDir"
echo "Needs glibc $glibc or later"
if [ -n "${MAX_GLIBC:-}" ] && [ "$(printf '%s\n%s\n' "$glibc" "$MAX_GLIBC" | sort -V | tail -1)" != "$MAX_GLIBC" ]; then
    fail "it needs glibc $glibc, newer than $MAX_GLIBC"
fi

echo "== Making the AppImage"
APPIMAGE="$OUT/Tsuzuku-$VERSION-x86_64.AppImage"
ARCH=x86_64 appimagetool-x86_64.AppImage --runtime-file "$TOOLS/runtime-x86_64" "$APPDIR" "$APPIMAGE"

echo "== Opening pictures with the AppImage (Xvfb)"
# Its data in a folder of its own, not the user's; X11 on the virtual server;
# in Chinese, so that Qt's own translation is loaded too.
SMOKE="$OUT/smoke-test"
mkdir -p "$SMOKE"
env -u WAYLAND_DISPLAY HOME="$SMOKE" XDG_CONFIG_HOME="$SMOKE/config" XDG_DATA_HOME="$SMOKE/data" \
    XDG_CACHE_HOME="$SMOKE/cache" QT_QPA_PLATFORM=xcb LANG=zh_TW.UTF-8 LC_ALL=zh_TW.UTF-8 \
    xvfb-run -a "$APPIMAGE" --screenshot "$SMOKE/screenshot.png" "$ROOT/tests/images/jpeg"
[ -f "$SMOKE/screenshot.png" ] || fail "the AppImage drew no screenshot"
log="$(find "$SMOKE/data" -name 'tsuzuku-*.log' | head -1)"
[ -n "$log" ] || fail "the AppImage wrote no log"
grep -q "Interface language: zh-TW" "$log" || fail "the AppImage did not start in Chinese (see $log)"
! grep -q "Qt's own translation" "$log" || fail "the AppImage did not find Qt's translation (see $log)"

echo
echo "AppImage: $APPIMAGE ($(du -m "$APPIMAGE" | cut -f1) MB)"
echo "Symbols: $SYMBOLS ($(du -m "$SYMBOLS" | cut -f1) MB)"
