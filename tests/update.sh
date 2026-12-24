#!/bin/sh
# Tests ../update.sh with a repository of this computer in place of GitHub's. run.sh starts it.
set -e
cd "$(dirname "$0")"
script=$PWD/../update.sh
dir=$(mktemp -d)
trap 'rm -rf "$dir"' EXIT
cd "$dir"
export HOME="$dir" GIT_CONFIG_GLOBAL="$dir/config" GIT_CONFIG_NOSYSTEM=1
git config --global url."$dir/remote".insteadOf https://github.com/azfasty/rustcord
git config --global user.name test
git config --global user.email test@example.com
git config --global init.defaultBranch main

git init -q remote
mkdir remote/plugins installed
cp "$script" remote/update.sh
cp "$script" installed
printf '#!/bin/sh\n[ ! -e plugins/broken.c ] && git rev-parse HEAD > ../version\n' > remote/install.sh
chmod +x remote/install.sh
publish() { echo "# $1" >> "remote/$1"; git -C remote add -A; git -C remote commit -qm "$1"; } # publish FILE
expect() { # expect STATUS MODE
    status=0
    installed/update.sh "$2" 2> log || status=$?
    [ $status = "$1" ] || { echo "update.sh $2 returned $status and not $1 ($3)"; cat log; exit 1; }
}
is_installed() { [ "$(cat installed/version)" = "$(git -C remote rev-parse "$1")" ] || { echo "update.sh installed something else than $1"; exit 1; }; }

publish plugins/one.c
git -C remote rev-parse HEAD > installed/version
expect 2 start "no source code yet"
[ ! -e installed/source ]
expect 1 now "the last version is there"
publish README.md
expect 1 now "nothing to compile"
publish plugins/two.c
expect 1 start "less than an hour after the last check"
is_installed HEAD~2
expect 0 now "a new version"
is_installed HEAD
expect 1 now "it is there now"
publish update.sh
touch -d "2 hours ago" installed/checked
expect 0 start "a new version, an hour later"
is_installed HEAD
publish plugins/broken.c
expect 3 now "it does not compile"
is_installed HEAD~1
echo 0123456789012345678901234567890123456789 > installed/version
expect 4 now "a version that was never published"
: > installed/version
expect 4 now "changed code"
mv remote gone
expect 2 now "no answer"
