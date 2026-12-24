#!/bin/sh
# Installs the last version of RustCord from GitHub, from its own copy of the source code. install.sh puts
# this next to the library, which runs it. With "start", Discord waits for it: at most once an hour, and not
# for long. It returns 0 for a new version, 1 if there is none, 2 if GitHub did not answer, 3 if the new
# version could not be installed, and 4 if the installed one is not from GitHub.
cd "$(dirname "$0")" || exit 3
export GIT_TERMINAL_PROMPT=0
seconds=60
if [ "$1" = start ]; then
    [ -d source ] || exit 2
    [ -z "$(find checked -mmin -60 2> /dev/null)" ] || exit 1
    seconds=3
fi
touch checked
exec 9< checked
flock -w $seconds 9 || exit 2
if [ ! -d source ]; then
    rm -rf source.new
    timeout $seconds git clone -q https://github.com/azfasty/rustcord source.new && mv source.new source || exit 2
fi
cd source || exit 3
timeout $seconds git fetch -q origin HEAD || exit 2
installed=$(cat ../version)
git cat-file -e "$installed^{commit}" 2> /dev/null || exit 4
# Other files, such as the list of badges, do not need a new library.
git diff --quiet "$installed" FETCH_HEAD -- plugins install.sh update.sh && exit 1
git reset -q --hard FETCH_HEAD && ./install.sh > /dev/null || exit 3
