#!/bin/bash
# Sets up Ubuntu 24.04 in WSL2 to build and test Tsuzuku on Linux from a
# Windows machine (docs/BUILD.md, "在 Windows 的 WSL 中"; docs/milestones/
# M19-linux-cross-platform.md). Run it as root from the repository's folder
# on Windows, after installing the distribution without launching it:
#
#   wsl --install Ubuntu-24.04 --no-launch --web-download
#   wsl -d Ubuntu-24.04 -u root -- bash scripts/wsl-setup.sh [user]
#   wsl --manage Ubuntu-24.04 --set-default-user <user>
#
# It makes the user (default: tsuzuku) with sudo, installs the packages of
# BUILD.md's Linux section plus what Qt's xcb platform plugin needs at run
# time (WSLg, Xvfb), Xvfb, CJK fonts, gcovr (scripts/coverage.sh) and Clang
# with its sanitizers (scripts/asan.sh); then, as that user, Qt the way CI
# installs it, vcpkg at the repository's baseline, a clone of this repository
# in the Linux file system (building on /mnt/c is slow) on the branch checked
# out on Windows, and CMakeUserPresets.json. Running it again only does what
# is missing.
set -euo pipefail

if [ "$(id -u)" -ne 0 ]; then
    echo "Run it as root: wsl -d Ubuntu-24.04 -u root -- bash scripts/wsl-setup.sh" >&2
    exit 2
fi
USER_NAME="${1:-tsuzuku}"
REPO_ON_WINDOWS="$(cd "$(dirname "$0")/.." && pwd)"
# As .github/workflows/ci.yml installs Qt.
QT_VERSION=6.12.1
AQT_SOURCE="git+https://github.com/miurahr/aqtinstall.git@5a49f2b391ae8ee1d3c0dd87f8b33c1d49a4deb7"
VCPKG_COMMIT="$(sed -n 's/.*"builtin-baseline": *"\([0-9a-f]*\)".*/\1/p' "$REPO_ON_WINDOWS/vcpkg.json")"
if [ -z "$VCPKG_COMMIT" ]; then
    echo "No builtin-baseline in $REPO_ON_WINDOWS/vcpkg.json" >&2
    exit 1
fi

if ! id -u "$USER_NAME" >/dev/null 2>&1; then
    useradd -m -s /bin/bash -G sudo "$USER_NAME"
fi
echo "$USER_NAME ALL=(ALL) NOPASSWD:ALL" > "/etc/sudoers.d/$USER_NAME"
chmod 440 "/etc/sudoers.d/$USER_NAME"

export DEBIAN_FRONTEND=noninteractive
apt-get update -q
apt-get install -y -q \
    build-essential cmake ninja-build git curl zip unzip tar pkg-config nasm \
    python3 python3-venv python3-pip \
    autoconf autoconf-archive automake libtool bison flex \
    libgl1-mesa-dev libegl1-mesa-dev libxkbcommon-dev libfontconfig1-dev libwayland-dev libxcb-cursor0 \
    libxcb-icccm4 libxcb-image0 libxcb-keysyms1 libxcb-randr0 libxcb-render-util0 \
    libxcb-shape0 libxcb-xinerama0 libxcb-xkb1 libxkbcommon-x11-0 libx11-xcb1 \
    libxrender1 libxi6 libsm6 libice6 libdbus-1-3 libglib2.0-0t64 libwayland-cursor0 \
    libwayland-egl1 xvfb xauth fonts-noto-cjk gcovr clang clang-tools-18 libclang-rt-18-dev

BRANCH="$(git -c safe.directory="$REPO_ON_WINDOWS" -C "$REPO_ON_WINDOWS" rev-parse --abbrev-ref HEAD)"
sudo -u "$USER_NAME" -H env QT_VERSION="$QT_VERSION" AQT_SOURCE="$AQT_SOURCE" \
    VCPKG_COMMIT="$VCPKG_COMMIT" REPO_ON_WINDOWS="$REPO_ON_WINDOWS" BRANCH="$BRANCH" \
    bash -euo pipefail <<'USER_PART'
cd "$HOME"  # not the Windows folder wsl started in: aqtinstall writes its log here
qt="$HOME/Qt/$QT_VERSION/gcc_64"
if [ ! -x "$qt/bin/qmake" ] && [ ! -x "$qt/bin/qmake6" ]; then
    python3 -m venv "$HOME/aqt"
    "$HOME/aqt/bin/pip" install -q "$AQT_SOURCE"
    "$HOME/aqt/bin/aqt" install-qt linux desktop "$QT_VERSION" linux_gcc_64 -m qtimageformats -O "$HOME/Qt"
fi

if [ ! -d "$HOME/dev/vcpkg/.git" ]; then
    mkdir -p "$HOME/dev"
    git clone -q https://github.com/microsoft/vcpkg "$HOME/dev/vcpkg"
fi
git -C "$HOME/dev/vcpkg" fetch -q origin
git -C "$HOME/dev/vcpkg" checkout -q "$VCPKG_COMMIT"
"$HOME/dev/vcpkg/bootstrap-vcpkg.sh" -disableMetrics >/dev/null
# In ~/.profile: login shells (wsl ... bash -lc) read it; ~/.bashrc stops
# early when not interactive.
grep -q 'VCPKG_ROOT' "$HOME/.profile" || echo 'export VCPKG_ROOT="$HOME/dev/vcpkg"' >> "$HOME/.profile"

git config --global --get-all safe.directory 2>/dev/null | grep -qx "$REPO_ON_WINDOWS" ||
    git config --global --add safe.directory "$REPO_ON_WINDOWS"
if [ ! -d "$HOME/tsuzuku/.git" ]; then
    git clone -q "$REPO_ON_WINDOWS" "$HOME/tsuzuku"
fi
git -C "$HOME/tsuzuku" fetch -q origin
git -C "$HOME/tsuzuku" checkout -q "$BRANCH"
git -C "$HOME/tsuzuku" merge -q --ff-only "origin/$BRANCH"

# The personal presets (docs/BUILD.md): Qt where aqtinstall put it; vcpkg's
# release-only triplet, as in CI (a Debug build of Tsuzuku links to it fine
# on Linux), so that the packages build once. VCPKG_ROOT in the presets too:
# commands run as "wsl -- cmake ..." start no login shell.
cat > "$HOME/tsuzuku/CMakeUserPresets.json" <<JSON
{
  "version": 3,
  "configurePresets": [
    {
      "name": "dev",
      "inherits": "linux-debug",
      "environment": { "VCPKG_ROOT": "\$env{HOME}/dev/vcpkg" },
      "cacheVariables": {
        "CMAKE_PREFIX_PATH": "\$env{HOME}/Qt/$QT_VERSION/gcc_64",
        "VCPKG_TARGET_TRIPLET": "x64-linux-release"
      }
    },
    {
      "name": "dev-release",
      "inherits": "linux-release",
      "environment": { "VCPKG_ROOT": "\$env{HOME}/dev/vcpkg" },
      "cacheVariables": {
        "CMAKE_PREFIX_PATH": "\$env{HOME}/Qt/$QT_VERSION/gcc_64",
        "VCPKG_TARGET_TRIPLET": "x64-linux-release"
      }
    },
    {
      "name": "dev-coverage",
      "inherits": "linux-coverage",
      "environment": { "VCPKG_ROOT": "\$env{HOME}/dev/vcpkg" },
      "cacheVariables": {
        "CMAKE_PREFIX_PATH": "\$env{HOME}/Qt/$QT_VERSION/gcc_64",
        "VCPKG_TARGET_TRIPLET": "x64-linux-release"
      }
    },
    {
      "name": "dev-asan",
      "inherits": "linux-asan",
      "environment": { "VCPKG_ROOT": "\$env{HOME}/dev/vcpkg" },
      "cacheVariables": {
        "CMAKE_PREFIX_PATH": "\$env{HOME}/Qt/$QT_VERSION/gcc_64",
        "VCPKG_TARGET_TRIPLET": "x64-linux-release"
      }
    }
  ],
  "buildPresets": [
    { "name": "dev", "configurePreset": "dev" },
    { "name": "dev-release", "configurePreset": "dev-release" },
    { "name": "dev-coverage", "configurePreset": "dev-coverage" },
    { "name": "dev-asan", "configurePreset": "dev-asan" }
  ],
  "testPresets": [
    { "name": "dev", "inherits": "test-defaults", "configurePreset": "dev" },
    { "name": "dev-release", "inherits": "test-defaults", "configurePreset": "dev-release" },
    { "name": "dev-coverage", "inherits": "test-defaults", "configurePreset": "dev-coverage" },
    { "name": "dev-asan", "inherits": "test-defaults", "configurePreset": "dev-asan" }
  ]
}
JSON
echo "Qt $QT_VERSION, vcpkg $(git -C "$HOME/dev/vcpkg" rev-parse --short HEAD), ~/tsuzuku on $BRANCH: ready"
USER_PART
