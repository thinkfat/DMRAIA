#!/usr/bin/env bash
# Build the optional decoder against the installed Codec 2 development library.
set -euo pipefail

usage() {
    printf '%s\n' 'Usage: bash tools/build-codec2-plugin.sh [ABSOLUTE_PLUGIN_DIRECTORY]'
}
if (($#)) && [[ "$1" == --help ]]; then
    usage
    exit 0
fi
if (($# > 1)); then
    usage >&2
    exit 2
fi
default_directory=
if [[ "${XDG_DATA_HOME:-}" == /* ]]; then
    default_directory="$XDG_DATA_HOME/dmr-analyzer/decoders"
elif [[ "${HOME:-}" == /* ]]; then
    default_directory="$HOME/.local/share/dmr-analyzer/decoders"
fi
destination=${1:-${DMR_AUDIO_DECODER_DIR-$default_directory}}
if [[ "$destination" != /* ]]; then
    echo 'Specify an absolute plugin directory.' >&2
    exit 2
fi
if ! pkg-config --exists codec2; then
    echo 'Install the Codec 2 development library and pkg-config.' >&2
    exit 1
fi

repo=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
plugin=dmr-audio-codec2.so
shared=(-shared -Wl,--no-undefined)
if [[ $(uname -s) == Darwin ]]; then
    shared=(-dynamiclib)
fi
mkdir -p "$destination"
staged=$(mktemp "$destination/.$plugin.XXXXXX")
trap 'rm -f -- "$staged"' EXIT
# pkg-config prints compiler flags as a shell word list.
# shellcheck disable=SC2046
"${CC:-cc}" -std=c99 -O2 -fPIC -fvisibility=hidden "${shared[@]}" \
    -I"$repo/include" $(pkg-config --cflags codec2) \
    "$repo/tools/codec2_plugin.c" $(pkg-config --libs codec2) -o "$staged"
chmod 755 "$staged"
mv -f -- "$staged" "$destination/$plugin"
printf 'Installed %s\n' "$destination/$plugin"
