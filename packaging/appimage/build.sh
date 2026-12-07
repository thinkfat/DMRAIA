#!/usr/bin/env bash
set -euo pipefail

repo_dir=$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)
build_dir=$(realpath -m "${1:?Usage: build.sh BUILD_DIR OUTPUT_DIR [VERSION]}")
output_dir=$(realpath -m "${2:?Usage: build.sh BUILD_DIR OUTPUT_DIR [VERSION]}")
version=${3:-}
if [[ -n "$version" && ! "$version" =~ ^[A-Za-z0-9][A-Za-z0-9.+_-]*$ ]]; then
    echo "Invalid AppImage version: $version" >&2
    exit 1
fi
output_name="DMR-Analyzer${version:+-${version}}-x86_64.AppImage"
release_sources=${DMR_APPIMAGE_RELEASE_SOURCES:-0}
if [[ "$release_sources" == 1 ]]; then
    revision=$(git -C "$repo_dir" rev-parse HEAD)
    if ! git -C "$repo_dir" diff --quiet "$revision" --; then
        echo "Commit all tracked changes before building release sources." >&2
        exit 1
    fi
    archive_prefix="DMR-Analyzer${version:+-${version}}"
    source_name="$archive_prefix-source.tar.gz"
fi
work_dir=$(mktemp -d)
audio_server=
analyzer=
cleanup() {
    for pid in "$analyzer" "$audio_server"; do
        if [[ -n "$pid" ]]; then
            kill "$pid" 2>/dev/null || true
            wait "$pid" 2>/dev/null || true
        fi
    done
    rm -rf -- "$work_dir"
}
trap cleanup EXIT

cmake -S "$repo_dir" -B "$build_dir" -DCMAKE_BUILD_TYPE=Release \
    -DBUILD_TESTING=ON -DDMR_BUILD_GUI=ON -DDMR_REFERENCE_DIR=
cmake --build "$build_dir" --parallel 4
ctest --test-dir "$build_dir" --output-on-failure

cd "$work_dir"
curl -fsSL --retry 3 -o linuxdeploy-x86_64.AppImage \
    https://github.com/linuxdeploy/linuxdeploy/releases/download/1-alpha-20251107-1/linuxdeploy-x86_64.AppImage
echo 'c20cd71e3a4e3b80c3483cef793cda3f4e990aca14014d23c544ca3ce1270b4d  linuxdeploy-x86_64.AppImage' | sha256sum --check
curl -fsSL --retry 3 -o linuxdeploy-plugin-qt-x86_64.AppImage \
    https://github.com/linuxdeploy/linuxdeploy-plugin-qt/releases/download/1-alpha-20250213-1/linuxdeploy-plugin-qt-x86_64.AppImage
echo '15106be885c1c48a021198e7e1e9a48ce9d02a86dd0a1848f00bdbf3c1c92724  linuxdeploy-plugin-qt-x86_64.AppImage' | sha256sum --check
chmod +x linuxdeploy-x86_64.AppImage linuxdeploy-plugin-qt-x86_64.AppImage

mkdir -p "$output_dir"
rtl_library=$(dpkg-query -L librtlsdr2 | grep '/librtlsdr\.so\.2$')
export APPIMAGE_EXTRACT_AND_RUN=1
export EXTRA_PLATFORM_PLUGINS=libqoffscreen.so
export QMAKE
QMAKE=$(command -v qmake6)
export LDAI_OUTPUT="$output_name"
install -Dm644 "$repo_dir/LICENSE" AppDir/usr/share/doc/dmr-analyzer/LICENSE
install -Dm644 "$repo_dir/README.md" AppDir/usr/share/doc/dmr-analyzer/README.md
./linuxdeploy-x86_64.AppImage --appdir AppDir \
    --executable "$build_dir/dmr_analyzer" --library "$rtl_library" \
    --desktop-file "$repo_dir/packaging/appimage/dmr-analyzer.desktop" \
    --icon-file "$repo_dir/packaging/appimage/dmr-analyzer.svg" \
    --plugin qt --output appimage

"./$output_name" --appimage-extract >/dev/null
cmp "$repo_dir/LICENSE" squashfs-root/usr/share/doc/dmr-analyzer/LICENSE
for library in librtlsdr.so.2 libqxcb.so libqoffscreen.so libpulse.so.0 \
               'libQt6Multimedia.so.6*'; do
    if [[ -z "$(find squashfs-root -name "$library" -print -quit)" ]]; then
        echo "Missing bundled library: $library" >&2
        exit 1
    fi
done
if [[ -n "$(find squashfs-root \( -name 'dmr-audio-*.so' -o -name 'libmbe.so*' -o -name 'libmbe-*.so*' \) -print -quit)" ]]; then
    echo "The release must not include an audio decoder plugin." >&2
    exit 1
fi

# Test playback with an external fixture. It is built after the AppImage
# and installed outside its file tree.
export DMR_AUDIO_DECODER_DIR="$work_dir/test-decoders"
mkdir -p "$DMR_AUDIO_DECODER_DIR"
"${CC:-cc}" -shared -fPIC -I"$repo_dir/include" "$repo_dir/tests/audio_plugin_fixture.c" \
    -o "$DMR_AUDIO_DECODER_DIR/dmr-audio-fixture.so"

# Give the packaged GUI a private audio server, independent of the runner's desktop.
install -d -m 700 "$work_dir/runtime"
export XDG_RUNTIME_DIR="$work_dir/runtime"
export PULSE_SERVER="unix:$work_dir/runtime/native"
pulseaudio -n --daemonize=no --use-pid-file=no --exit-idle-time=-1 \
    -L "module-native-protocol-unix socket=$XDG_RUNTIME_DIR/native auth-anonymous=1" \
    -L 'module-null-sink sink_name=dmr_test' >pulse.log 2>&1 &
audio_server=$!
for ((i=0;i<50;++i)); do
    if pactl set-default-sink dmr_test 2>/dev/null; then break; fi
    sleep .1
done
if ! pactl set-default-sink dmr_test; then
    cat pulse.log >&2
    exit 1
fi

# Eight seconds of 64 kS/s CF32 drive the normal replay and playback path.
truncate -s "$((8 * 64000 * 8))" silence.cfile
XDG_CONFIG_HOME="$work_dir/config" QT_QPA_PLATFORM=offscreen \
    timeout 15s ./squashfs-root/AppRun "$work_dir/silence.cfile" >analyzer.log 2>&1 &
analyzer=$!
for ((i=0;i<50;++i)); do
    if pactl list short sinks | grep -Eq '^[0-9]+[[:space:]]+dmr_test[[:space:]].*[[:space:]]RUNNING$'; then
        break
    fi
    sleep .1
done
if ((i==50)); then
    echo "The packaged analyzer did not start an audio stream." >&2
    cat analyzer.log pulse.log >&2
    exit 1
fi
echo "AppImage audio stream verified."

if [[ "$release_sources" == 1 ]]; then
    python3 "$repo_dir/packaging/appimage/package_sources.py" \
        squashfs-root "$output_name" "$revision" "$source_name" SOURCES.md
    git -C "$repo_dir" archive --format=tar.gz --prefix="$archive_prefix/" \
        "$revision" > "$source_name"
    install -m 644 "$source_name" SOURCES.md "$output_dir/"
fi
install -m 755 "$output_name" "$output_dir/$output_name"
cd "$output_dir"
sha256sum "$output_name" > "$output_name.sha256"
