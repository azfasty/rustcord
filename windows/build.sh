#!/bin/sh
# Compiles RustCord for Windows, on Linux: build/windows gets RustCord.exe, rustcord.dll and what updates need to know
# about them. It needs Zig, which has everything else: pip install ziglang==0.17.1
set -e
cd "$(dirname "$0")/.."
compile="${ZIG:-python3 -m ziglang} cc -target x86_64-windows-gnu -municode -O2 -s -Wall -Wextra -Wno-format"
libraries="-lpthread -lole32 -lshell32 -lshlwapi -lbcrypt -lwinhttp"
out=build/windows
mkdir -p $out
$compile -shared -o $out/rustcord.dll plugins/*.c $libraries
$compile -Wl,--subsystem,windows $DEFINES -o $out/RustCord.exe windows/launcher.c plugins/missing.c $libraries -luuid -ladvapi32
cd $out
rm -f ./*.pdb ./*.lib
{ git rev-parse HEAD; sha256sum rustcord.dll RustCord.exe; } > version
