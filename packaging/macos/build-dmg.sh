#!/usr/bin/env bash
set -euo pipefail

bundle=${1:?Usage: build-dmg.sh APP OUTPUT_DIRECTORY VERSION}
output=${2:?Usage: build-dmg.sh APP OUTPUT_DIRECTORY VERSION}
version=${3:?Usage: build-dmg.sh APP OUTPUT_DIRECTORY VERSION}
[[ "$version" =~ ^[A-Za-z0-9][A-Za-z0-9.+_-]*$ ]]

repo_dir=$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)
stage=$(mktemp -d)
launch_log=$(mktemp)
trap 'rm -rf -- "$stage" "$launch_log"' EXIT
app="$stage/DMR Analyzer.app"
ditto "$bundle" "$app"
frameworks="$app/Contents/Frameworks"
mkdir -p "$frameworks" "$app/Contents/Resources" "$output"
install -m 644 "$repo_dir/LICENSE" "$app/Contents/Resources/LICENSE"
install -m 644 "$repo_dir/README.md" "$app/Contents/Resources/README.md"

"${QT_DIR:?Set QT_DIR to the Qt SDK directory}/bin/macdeployqt" "$app"

rtl_prefix=$(brew --prefix librtlsdr)
usb_prefix=$(brew --prefix libusb)
rtl="$frameworks/librtlsdr.dylib"
usb="$frameworks/libusb-1.0.0.dylib"
install -m 755 "$rtl_prefix/lib/librtlsdr.dylib" "$rtl"
install -m 755 "$usb_prefix/lib/libusb-1.0.0.dylib" "$usb"
usb_dependency=$(otool -L "$rtl" | awk 'NR > 2 && /libusb-1\.0/ {print $1}')
test -n "$usb_dependency"
install_name_tool -id "@rpath/${rtl##*/}" "$rtl"
install_name_tool -id "@rpath/${usb##*/}" "$usb"
install_name_tool -change "$usb_dependency" "@loader_path/${usb##*/}" "$rtl"

test -f "$app/Contents/PlugIns/platforms/libqcocoa.dylib"
test -n "$(find "$app/Contents/PlugIns/multimedia" -name '*.dylib' -print)"
codesign --force --deep --sign - "$app"
codesign --verify --deep --strict "$app"

"$app/Contents/MacOS/DMR Analyzer" > "$launch_log" 2>&1 &
analyzer=$!
sleep 3
if ! kill "$analyzer" 2>/dev/null; then
    cat "$launch_log" >&2
    exit 1
fi
wait "$analyzer" 2>/dev/null || true

ln -s /Applications "$stage/Applications"
dmg="DMR-Analyzer-${version}-macOS-arm64.dmg"
hdiutil create -quiet -volname "DMR Analyzer" -srcfolder "$stage" \
    -format UDZO "$output/$dmg"
hdiutil verify -quiet "$output/$dmg"
cd "$output"
shasum -a 256 "$dmg" > "$dmg.sha256"
