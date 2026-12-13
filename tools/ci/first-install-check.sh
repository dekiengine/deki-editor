#!/usr/bin/env bash
#
# What someone with a new Linux PC does first: unpack the downloaded archive,
# make a project and build it, with nothing else installed but git, which
# Deki's Setup screen asks for before anything opens.
#
# The Linux counterpart of first-install-check.ps1. The editor runs with a PATH
# of the system's own folders and a new, empty home, so nothing a developer
# machine or a CI image has (CMake, Python, GCC, an earlier install's
# toolchains or settings) can stand in for what the archive should carry. The
# check first proves those tools are out of reach, so a machine that has them
# cannot make it pass by accident. Run it on a plain distribution with only
# what a desktop has (CI: a bare ubuntu container with X and GL libraries).
#
# Usage: tools/ci/first-install-check.sh <DekiEditor-*-linux-x86_64.tar.gz> [--master] [--firmware] [--keep]
#   --master    each package of the new project at its master branch rather
#               than the registry's release, as CI tests an editor with
#   --firmware  also build the project as a desktop program (native_simulator)
#   --keep      leave the unpacked archive and project for a look afterwards

set -euo pipefail

archive=""
master=0
firmware=0
keep=0
for arg in "$@"; do
    case "$arg" in
        --master) master=1 ;;
        --firmware) firmware=1 ;;
        --keep) keep=1 ;;
        -*) echo "error: unknown option $arg" >&2; exit 2 ;;
        *) archive="$arg" ;;
    esac
done
if [[ -z "$archive" || ! -f "$archive" ]]; then
    echo "usage: $0 <DekiEditor-*-linux-x86_64.tar.gz> [--master] [--firmware] [--keep]" >&2
    exit 2
fi
archive="$(cd "$(dirname "$archive")" && pwd)/$(basename "$archive")"

root="$(mktemp -d "${TMPDIR:-/tmp}/deki-first-install-XXXXXX")"
home="$root/user"
# Under a folder called tests, as people keep projects (~/deki/tests/<name>):
# a build that matched tests/ on the whole path once left out every package.
projects="$root/tests"
mkdir -p "$home" "$projects"
if [[ "$keep" == "0" ]]; then
    trap 'rm -rf "$root"' EXIT
fi

tar -xzf "$archive" -C "$root"
editor="$(find "$root" -maxdepth 2 -name DekiEditor -type f | head -n1)"
if [[ -z "$editor" ]]; then
    echo "error: no DekiEditor in $archive" >&2
    exit 1
fi

# A desktop's PATH and nothing else; a new home, so no settings or toolchains
# of an earlier install are found.
clean=(env -i PATH=/usr/bin:/bin HOME="$home" LANG=C.UTF-8 TMPDIR="${TMPDIR:-/tmp}")
if [[ -n "${DISPLAY:-}" ]]; then
    clean+=(DISPLAY="$DISPLAY")
fi

reachable=""
if ! "${clean[@]}" sh -c "command -v git" >/dev/null 2>&1; then
    echo "error: no git in /usr/bin or /bin: Deki needs it, as its Setup screen says. Install it first." >&2
    exit 1
fi
for tool in cmake ninja make python python3 gcc g++ cc c++; do
    if "${clean[@]}" sh -c "command -v $tool" >/dev/null 2>&1; then
        reachable="$reachable $tool"
    fi
done
if [[ -n "$reachable" ]]; then
    echo "error: not a clean machine:$reachable still on PATH." >&2
    exit 1
fi

# Headless where there is no display: the editor opens no window for these
# verbs, but SDL still wants one.
run=("${clean[@]}")
if [[ -z "${DISPLAY:-}" ]]; then
    if ! command -v xvfb-run >/dev/null 2>&1; then
        echo "error: no display and no xvfb-run." >&2
        exit 1
    fi
    run=(xvfb-run -a "${clean[@]}")
fi

failed=""
invoke() {
    if "${run[@]}" "$editor" "$@"; then
        echo "    $1: ok"
    else
        failed="DekiEditor $1 failed (exit $?)."
        return 1
    fi
}

echo "==> First install from $(basename "$archive") (git, but no CMake, Python or GCC on PATH)"
project="$projects/first-project"
{
    invoke --new-project first-project "$projects" &&
    if [[ "$master" == "1" ]]; then
        # The package names: the keys of the manifest's "packages" object,
        # read without Python, which a clean machine need not have.
        names="$(awk '/^  "packages": \{/ { inside = 1; next }
                      inside && /^  [}]/ { inside = 0 }
                      inside && match($0, /^    "[^"]+"/) { print substr($0, 6, RLENGTH - 6) }' \
                     "$project/deki-packages.json")"
        for name in $names; do
            invoke --packages-add "$name" --version branch:master "$project" || break
        done
        [[ -z "$failed" ]]
    fi &&
    invoke --build-code "$project" &&
    if [[ "$firmware" == "1" ]]; then
        invoke --build-firmware --platform native_simulator "$project"
    fi
} || true

if [[ -n "$failed" ]]; then
    for log in "$home/.deki-editor/Editor.log" "$home/.config/DekiEditor/Editor.log"; do
        [[ -f "$log" ]] && tail -n 80 "$log"
    done
    echo "error: $failed" >&2
    exit 1
fi
echo "    a new project built with nothing installed"
