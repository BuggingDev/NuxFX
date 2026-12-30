#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
set -eu
here=$(cd "$(dirname "$0")" && pwd)
. "$here/common.sh"
out="$AEGNUX_HOME/lib/nuxfx-launch"
mkdir -p "$(dirname "$out")"
tmp=$(mktemp "$out.XXXXXXXX")
trap 'rm -f -- "$tmp"' EXIT
"${CC:-cc}" -std=c11 -O2 -Wall -Wextra -o "$tmp" "$here"/tools/{launch,gpu,playback,prefs,startup_pages}.c -ldl -pthread
chmod 755 "$tmp"
mv -f -- "$tmp" "$out"
# The module cache: a program that fills it, and the library that Wine is started with. A running
# After Effects keeps the old files, because the new ones get their names by renaming.
tmp=$(mktemp "$out.XXXXXXXX")
"${CC:-cc}" -std=c11 -O2 -Wall -Wextra -o "$tmp" "$here/tools/image_cache.c"
chmod 755 "$tmp"
mv -f -- "$tmp" "$AEGNUX_HOME/lib/nuxfx-images"
tmp=$(mktemp "$out.XXXXXXXX")
"${CC:-cc}" -std=c11 -O2 -Wall -Wextra -fPIC -shared -fvisibility=hidden -o "$tmp" "$here/tools/image_map.c"
chmod 755 "$tmp"
mv -f -- "$tmp" "$AEGNUX_HOME/lib/nuxfx_images.so"
# The library that draws the disabled entries of the menus once, in grey.
tmp=$(mktemp "$out.XXXXXXXX")
"${CC:-cc}" -std=c11 -O2 -Wall -Wextra -fPIC -shared -fvisibility=hidden -o "$tmp" "$here/tools/menu_text.c" -ldl
chmod 755 "$tmp"
mv -f -- "$tmp" "$AEGNUX_HOME/lib/nuxfx_menu.so"
# The library that tells After Effects how much memory it may count on.
tmp=$(mktemp "$out.XXXXXXXX")
"${CC:-cc}" -std=c11 -O2 -Wall -Wextra -fPIC -shared -fvisibility=hidden -o "$tmp" "$here/tools/memory_size.c" -ldl
chmod 755 "$tmp"
mv -f -- "$tmp" "$AEGNUX_HOME/lib/nuxfx_memory.so"
# The Vulkan layer that makes After Effects' panels open faster on NVIDIA.
mkdir -p "$AEGNUX_HOME/lib/vulkan"
tmp=$(mktemp "$out.XXXXXXXX")
"${CC:-cc}" -std=c11 -O2 -Wall -Wextra -D_GNU_SOURCE -fPIC -shared -fvisibility=hidden -o "$tmp" "$here/tools/vk_startup.c" -pthread -ldl
chmod 755 "$tmp"
mv -f -- "$tmp" "$AEGNUX_HOME/lib/vulkan/nuxfx_startup.so"
tmp=$(mktemp "$out.XXXXXXXX")
cat > "$tmp" <<'JSON'
{
    "file_format_version": "1.2.0",
    "layer": {
        "name": "VK_LAYER_NUXFX_startup",
        "type": "GLOBAL",
        "library_path": "./nuxfx_startup.so",
        "api_version": "1.4.0",
        "implementation_version": "1",
        "description": "Faster swapchains for After Effects' panels"
    }
}
JSON
chmod 644 "$tmp"
mv -f -- "$tmp" "$AEGNUX_HOME/lib/vulkan/nuxfx_startup.json"
# The Vulkan layer that keeps a panel's last frame from getting lost (Wine's X11 driver).
tmp=$(mktemp "$out.XXXXXXXX")
"${CC:-cc}" -std=gnu11 -O2 -Wall -Wextra -fPIC -shared -fvisibility=hidden -o "$tmp" "$here/tools/vk_present.c" -pthread -ldl
chmod 755 "$tmp"
mv -f -- "$tmp" "$AEGNUX_HOME/lib/vulkan/nuxfx_present.so"
tmp=$(mktemp "$out.XXXXXXXX")
cat > "$tmp" <<'JSON'
{
    "file_format_version": "1.2.0",
    "layer": {
        "name": "VK_LAYER_NUXFX_present",
        "type": "GLOBAL",
        "library_path": "./nuxfx_present.so",
        "api_version": "1.4.0",
        "implementation_version": "1",
        "description": "A present to a window that Wine copies returns once the frame is there"
    }
}
JSON
chmod 644 "$tmp"
mv -f -- "$tmp" "$AEGNUX_HOME/lib/vulkan/nuxfx_present.json"
