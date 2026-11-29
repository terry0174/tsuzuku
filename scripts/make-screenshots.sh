#!/usr/bin/env bash
# Takes the screenshots of the README (docs/images) on Linux, of the pages
# that tsuzuku-make-test-images --demo draws: nobody's files, and the same
# every time (docs/milestones/M20-packaging-release.md).
#
#   scripts/make-screenshots.sh [<build folder>]    (default: build/dev-release)
#
# For each language of the interface: the thumbnail mode of a folder of
# fifteen volumes (five folders, ten comic book archives; the third read to its
# page 13), and pages 4 and 5 of the first volume side by side, right to left;
# in the window's first size and the default theme. The files' times are fixed
# and shown in UTC, so the status bar shows the same date every time. The window is drawn on a
# virtual X server (xvfb-run), not on the desktop; the Chinese interface
# needs the Noto CJK fonts (fonts-noto-cjk).
#
# The location bar shows the folder's path, so the volumes are put in ~/Manga
# and ~/漫畫 for the time of the run: refused if either is there already.
# The settings, the reading history, the caches and the logs go to a
# temporary folder (XDG_*), not the user's.
set -euo pipefail

repo="$(cd "$(dirname "$0")/.." && pwd)"
build="$(cd "${1:-$repo/build/dev-release}" && pwd)"
tsuzuku="$(find "$build" -maxdepth 2 -type f -name tsuzuku | head -1)"
generator="$(find "$build" -maxdepth 3 -type f -name tsuzuku-make-test-images | head -1)"
if [ -z "$tsuzuku" ] || [ -z "$generator" ]; then
    echo "tsuzuku or tsuzuku-make-test-images is not built in $build" >&2
    exit 1
fi
for command in xvfb-run python3; do
    if ! command -v "$command" > /dev/null; then
        echo "$command is missing" >&2
        exit 1
    fi
done

languages=(en zh-TW)
declare -A roots=([en]="$HOME/Manga" [zh-TW]="$HOME/漫畫")
declare -A volume_names=([en]="Volume %02d" [zh-TW]="第%02d卷")
declare -A locales=([en]="en_US.UTF-8" [zh-TW]="zh_TW.UTF-8")
for language in "${languages[@]}"; do
    if [ -e "${roots[$language]}" ]; then
        echo "${roots[$language]} is there already: move it away first" >&2
        exit 1
    fi
done

# Only now: the folders removed on the way out are this run's.
temp="$(mktemp -d)"
cleanup() {
    rm -rf "$temp"
    for language in "${languages[@]}"; do
        rm -rf "${roots[$language]}"
    done
}
trap cleanup EXIT

"$generator" --demo "$temp/pages" > /dev/null
out="$repo/docs/images"
mkdir -p "$out"

for language in "${languages[@]}"; do
    root="${roots[$language]}"
    mkdir -p "$root"
    for volume in $(seq 15); do
        # shellcheck disable=SC2059  # the names are the formats
        name="$(printf "${volume_names[$language]}" "$volume")"
        pages="$temp/pages/$(printf %02d "$volume")"
        if [ "$volume" -le 5 ]; then
            cp -r "$pages" "$root/$name"
        else
            python3 - "$pages" "$root/$name.cbz" << 'EOF'
import os
import sys
import zipfile

pages, archive = sys.argv[1], sys.argv[2]
with zipfile.ZipFile(archive, "w", zipfile.ZIP_STORED) as zip_file:
    for name in sorted(os.listdir(pages)):
        zip_file.write(os.path.join(pages, name), name)
EOF
        fi
    done
    find "$root" -exec touch -d "2026-11-30 12:00 UTC" {} +

    home="$temp/$language"
    mkdir -p "$home/config/Tsuzuku" "$home/data/Tsuzuku"
    cat > "$home/config/Tsuzuku/settings.json" << EOF
{
    "ui": { "language": "$language" },
    "viewer": { "double_page": { "enabled": true } }
}
EOF
    # shellcheck disable=SC2059
    third="$(printf "${volume_names[$language]}" 3)"
    cat > "$home/data/Tsuzuku/history.json" << EOF
{
    "version": "1.0",
    "entries": [
        {
            "location": { "host": "$root/$third", "inner": "" },
            "page_name": "013.jpg",
            "page_index": 12,
            "total_pages": $(find "$temp/pages/03" -name '*.jpg' | wc -l),
            "mode": "preview",
            "updated": "2026-11-30T12:00:00Z"
        }
    ]
}
EOF

    # shellcheck disable=SC2059
    first="$(printf "${volume_names[$language]}" 1)"
    for shot in "thumbnails|$root" "preview|$root/$first/004.jpg"; do
        file="$out/${shot%%|*}-$language.png"
        rm -f "$file"
        if ! env -u WAYLAND_DISPLAY QT_QPA_PLATFORM=xcb LANG="${locales[$language]}" TZ=UTC \
            XDG_CONFIG_HOME="$home/config" XDG_DATA_HOME="$home/data" \
            XDG_CACHE_HOME="$home/cache" XDG_STATE_HOME="$home/state" \
            xvfb-run -a -s "-screen 0 1920x1080x24" \
            "$tsuzuku" --screenshot "$file" "${shot#*|}" > "$temp/run.log" 2>&1 ||
            [ ! -s "$file" ]; then
            cat "$temp/run.log" >&2
            echo "no screenshot: $file" >&2
            exit 1
        fi
        echo "$file"
    done
done
