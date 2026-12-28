#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
set -eu
here=$(cd "$(dirname "$0")" && pwd)
. "$here/common.sh"
# The shared installer already handles Windows installers, audio, and Premiere packages.
if aegnux_shared && [ "$#" -ge 1 ]; then
    helper="${AEGNUX_PR_HOME:-$HOME/.local/share/premierenux}/scripts/install_plugin.sh"
    case "${1,,}" in
        *.exe|*.msi|*.ccx|*.vst3|*.prm|*.7z|*.rar|--influx|--remove-influx|--restore)
            [ -x "$helper" ] || { echo "Missing PremiereNux helper: $helper" >&2; exit 1; }
            exec "$helper" "$@" ;;
    esac
fi
exec python3 -IB "$here/install_plugin.py" "$@"
