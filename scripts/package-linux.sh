#!/usr/bin/env bash
set -euo pipefail
build_dir="${1:?Usage: package-linux.sh BUILD_DIR OUTPUT_DIR [QT_BIN_DIR]}"
output_dir="${2:?Usage: package-linux.sh BUILD_DIR OUTPUT_DIR [QT_BIN_DIR]}"
qt_bin="${3:-$(dirname "$(command -v qmake)")}"
binary="$build_dir/ChipLab"
[[ -x "$binary" ]] || { echo "ChipLab binary not found: $binary" >&2; exit 1; }
diagnose="$build_dir/chiplab-diagnose"
[[ -x "$diagnose" ]] || { echo "chiplab-diagnose binary not found: $diagnose" >&2; exit 1; }
command -v linuxdeployqt >/dev/null || { echo "Install linuxdeployqt before packaging" >&2; exit 1; }
[[ -x "$qt_bin/qmake" ]] || { echo "Qt qmake not found in $qt_bin" >&2; exit 1; }
script_dir="$(cd "$(dirname "$0")" && pwd)"
output_dir="$(mkdir -p "$output_dir" && cd "$output_dir" && pwd)"
stage="$output_dir/ChipLab.AppDir"
rm -rf "$stage"
mkdir -p "$stage/usr/bin" "$stage/usr/share/applications" "$stage/usr/share/icons/hicolor/256x256/apps"
cp "$binary" "$stage/usr/bin/ChipLab"
cp "$diagnose" "$stage/usr/bin/chiplab-diagnose"
cp "$script_dir/../README.md" "$stage/README.md"
cp "$script_dir/../assets/chiplab.desktop" "$stage/usr/share/applications/chiplab.desktop"
cp "$script_dir/../assets/chiplab.png" "$stage/usr/share/icons/hicolor/256x256/apps/chiplab.png"
(
  cd "$output_dir"
  linuxdeployqt "$stage/usr/share/applications/chiplab.desktop" -executable="$stage/usr/bin/chiplab-diagnose" -qmake="$qt_bin/qmake" -appimage
)
appimage="$(find "$output_dir" -maxdepth 1 -type f -name '*.AppImage' -print -quit)"
[[ -n "$appimage" ]] || { echo "linuxdeployqt did not produce an AppImage" >&2; exit 1; }
mv "$appimage" "$output_dir/ChipLab-linux-x86_64.AppImage"
echo "$output_dir/ChipLab-linux-x86_64.AppImage"
