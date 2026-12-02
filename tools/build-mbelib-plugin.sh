#!/usr/bin/env bash
# Build the optional decoder locally from upstream source.
set -euo pipefail

if (($#)) && [[ "$1" == --help ]]; then
    printf '%s\n' 'Usage: build-mbelib-plugin.sh [ABSOLUTE_PLUGIN_DIRECTORY]' \
        'Build and install an optional mbelib plugin for the current user.' \
        'Check the upstream patent notice and local requirements before building.'
    exit 0
fi
if (($#>1)); then
    echo 'Usage: build-mbelib-plugin.sh [ABSOLUTE_PLUGIN_DIRECTORY]' >&2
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

repo=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
work=$(mktemp -d)
staged=
cleanup() {
    if [[ -n "$staged" ]]; then rm -f -- "$staged"; fi
    rm -rf -- "$work"
}
trap cleanup EXIT

revision=9a04ed5c78176a9965f3d43f7aa1b1f5330e771f
git -C "$work" init --quiet
git -C "$work" fetch --quiet --depth=1 https://github.com/szechyjs/mbelib.git "$revision"
git -C "$work" checkout --quiet --detach FETCH_HEAD

plugin=dmr-audio-mbelib.so
"${CC:-cc}" -std=gnu99 -O2 -fPIC -fvisibility=hidden -shared -Wl,--no-undefined \
    -I"$repo/include" -I"$work" "$repo/tools/mbelib_plugin.c" \
    "$work/ecc.c" "$work/mbelib.c" "$work/ambe3600x2450.c" -lm -o "$work/$plugin"

mkdir -p "$destination"
{
    cat "$work/COPYRIGHT"
    printf '\nDMR interleave table notice\n\n'
    sed -n '1,/^ \*\//p' "$repo/tools/dmr_ambe_interleave.h"
} > "$work/$plugin.COPYRIGHT"
install -m 644 "$work/$plugin.COPYRIGHT" "$destination/$plugin.COPYRIGHT"
staged=$(mktemp "$destination/.$plugin.XXXXXX")
install -m 755 "$work/$plugin" "$staged"
mv -fT -- "$staged" "$destination/$plugin"
staged=
printf 'Installed %s\n' "$destination/$plugin"
