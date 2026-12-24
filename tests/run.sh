#!/bin/sh
# Runs every test. Discord is not needed.
set -e
cd "$(dirname "$0")"
dir=$(mktemp -d)
trap 'rm -rf "$dir"' EXIT
for test in *.c; do
    gcc -Wall -Wextra -g -fsanitize=address,undefined -fexceptions -o "$dir/test" "$test" -lm
    ASAN_OPTIONS=detect_leaks=0 "$dir/test" 2> "$dir/log" || { cat "$dir/log"; exit 1; }
done
./update.sh
echo "All tests passed."
