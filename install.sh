#!/bin/sh
# Compiles RustCord and makes the Discord entry of the app menu load it. Discord's own files do not
# change. Use --remove to undo it.
set -e
cd "$(dirname "$0")"
data=${XDG_DATA_HOME:-$HOME/.local/share}
library=$data/rustcord/rustcord.so
entry=$data/applications/discord.desktop
system=/usr/share/applications/discord.desktop

if [ -e "$entry" ] && ! grep -q rustcord.so "$entry"; then
    echo "$entry already exists and is not from RustCord. Move it away first." >&2
    exit 1
fi
if [ "$1" = --remove ]; then
    rm -f "$entry"
    rm -rf "$data/rustcord"
    echo "Removed. Restart Discord."
    exit
fi
if [ ! -e "$system" ]; then
    echo "Discord is not installed: $system does not exist." >&2
    exit 1
fi

mkdir -p "$data/rustcord" "$data/applications"
# A new file, since Discord may be using the old one.
gcc -Wall -Wextra -shared -fPIC -O2 -fexceptions -o "$library.new" plugins/*.c -lm
mv "$library.new" "$library"
cp update.sh "$data/rustcord/update.sh.new"
mv "$data/rustcord/update.sh.new" "$data/rustcord/update.sh"
# Changed code has no version, so that updates never replace it.
{ [ -z "$(git status --porcelain -- plugins install.sh update.sh)" ] && git rev-parse HEAD; } > "$data/rustcord/version" 2> /dev/null || true
sed "s|^Exec=|Exec=env LD_PRELOAD=$library |" "$system" > "$entry.new"
mv "$entry.new" "$entry"
echo "Installed. Quit Discord, then start it from the app menu."
