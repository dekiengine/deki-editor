#!/usr/bin/env bash
# Builds a new project's firmware for ESP-IDF boards:
#
#     tools/ci/build-boards.sh <branch> <work dir> <board>... -- <editor command...>
#
# A new project in <work dir>, with each board's package (deki-lilygo-boards for
# lilygo_t_deck_plus: deki-<maker>-boards) and everything it requires added at
# <branch> (tools/ci/add-packages.sh), then each board's firmware built. A
# board's console is on USB on some boards and on a UART on others, and code
# can build for one and not the other: list a board of each.
#
# PACKAGE_UNDER_TEST, when set, is the directory of a package checked out at
# the commit under test: it replaces the copy added at <branch>.
#
# ESP-IDF must be installed, or INSTALL_ESP_IDF=1 set to install it here
# (--install-toolchain esp-idf, which installs again even when it is there).

set -euo pipefail

if [ $# -lt 4 ]; then
    sed -n '2,4p' "$0"
    exit 1
fi

branch=$1
work=$2
shift 2

boards=""
while [ $# -gt 0 ] && [ "$1" != "--" ]; do
    boards="$boards $1"
    shift
done
if [ $# -eq 0 ] || [ -z "$boards" ]; then
    echo "No board, or no -- before the editor command"
    exit 1
fi
shift

here=$(cd "$(dirname "$0")" && pwd)
mkdir -p "$work"
project="$work/boards"
rm -rf "$project"
"$@" --new-project boards "$work"

board_packages=""
for board in $boards; do
    pkg="deki-${board%%_*}-boards"
    case " $board_packages " in *" $pkg "*) ;; *) board_packages="$board_packages $pkg" ;; esac
done
# shellcheck disable=SC2086
bash "$here/add-packages.sh" "$branch" "$project" $board_packages -- "$@"

if [ -n "${PACKAGE_UNDER_TEST:-}" ]; then
    name=$(basename "$PACKAGE_UNDER_TEST")
    echo "=== $name at the commit under test"
    rm -rf "$project/packages/$name"
    cp -R "$PACKAGE_UNDER_TEST" "$project/packages/$name"
    rm -rf "$project/packages/$name/.git"
fi

if [ "${INSTALL_ESP_IDF:-0}" = "1" ]; then
    first=${boards# }
    first=${first%% *}
    "$@" --install-toolchain esp-idf --platform "$first" "$project"
fi

for board in $boards; do
    echo "=== $board"
    "$@" --build-firmware --platform "$board" "$project"
done
