#!/usr/bin/env bash
set -euo pipefail
build_dir="${1:?Usage: package-macos.sh BUILD_DIR OUTPUT_DIR [QT_BIN_DIR]}"
output_dir="${2:?Usage: package-macos.sh BUILD_DIR OUTPUT_DIR [QT_BIN_DIR]}"
qt_bin="${3:-$(dirname "$(command -v macdeployqt)")}"
app="$build_dir/ChipLab.app"
[[ -d "$app" ]] || { echo "ChipLab.app not found: $app" >&2; exit 1; }
diagnose="$build_dir/chiplab-diagnose"
[[ -x "$diagnose" ]] || { echo "chiplab-diagnose not found: $diagnose" >&2; exit 1; }
deploy="$qt_bin/macdeployqt"
[[ -x "$deploy" ]] || { echo "macdeployqt not found: $deploy" >&2; exit 1; }
mkdir -p "$output_dir"
cp "$diagnose" "$app/Contents/MacOS/chiplab-diagnose"
"$deploy" "$app" -executable="$app/Contents/MacOS/chiplab-diagnose" -always-overwrite
cp "$(dirname "$0")/../README.md" "$app/Contents/Resources/ChipLab-README.md"
ditto -c -k --sequesterRsrc --keepParent "$app" "$output_dir/ChipLab-macos.zip"
echo "$output_dir/ChipLab-macos.zip"
