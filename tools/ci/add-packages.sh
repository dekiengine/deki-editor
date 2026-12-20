#!/usr/bin/env bash
# Puts a project's packages at a branch, as they are about to be released:
#
#     tools/ci/add-packages.sh <branch> <project> [<package>...] -- <editor command...>
#
# Every package the project declares, each <package> named, and every package
# those pulled in, go in with --packages-add at <branch> where the package's
# repository has that branch, else at master. The registry still has the last
# release's, which is what a package pulled in as a dependency would get.
#
# Adding a package rebuilds the project, and that rebuild fails while a package
# it needs is still the released one: deki-2d's new code goes in before the
# deki-input it calls. So a failed rebuild is no failure here, and a package
# that did not go in is. The build that comes next checks that they work
# together.
#
# Plain bash 3.2 (macOS's), git and awk: no Python, which a clean machine need
# not have.

set -euo pipefail

if [ $# -lt 4 ]; then
    sed -n '2,4p' "$0"
    exit 1
fi

branch=$1
project=$2
shift 2

named=""
while [ $# -gt 0 ] && [ "$1" != "--" ]; do
    named="$named $1"
    shift
done
if [ $# -eq 0 ]; then
    echo "No -- before the editor command"
    exit 1
fi
shift

# The keys of the manifest's "packages" object, as the editor writes it.
declared() {
    awk '/^  "packages": \{/ { inside = 1; next }
         inside && /^  [}]/ { inside = 0 }
         inside && match($0, /^    "[^"]+"/) { print substr($0, 6, RLENGTH - 6) }' \
        "$project/deki-packages.json"
}

branch_of() {
    if [ "$branch" != "master" ] &&
        git ls-remote --exit-code --heads "https://github.com/dekiengine/$1" "$branch" >/dev/null 2>&1; then
        echo "$branch"
    else
        echo master
    fi
}

added=" "
add() {
    local name=$1
    local at
    at=$(branch_of "$name")
    local out
    out=$("${editor[@]}" --packages-add "$name" --version "branch:$at" "$project" 2>&1) || true
    printf '%s\n' "$out"
    if ! printf '%s\n' "$out" | grep -q "^Installed $name @ branch:$at"; then
        echo "::error::$name did not go in at branch:$at"
        exit 1
    fi
    added="$added$name "
}

editor=("$@")

# The declared and named ones, then whatever they pulled in, until nothing new
# turns up: a package pulled in from the registry can pull in more.
for name in $(declared) $named; do
    case "$added" in *" $name "*) continue ;; esac
    add "$name"
done
while :; do
    more=""
    for dir in "$project"/packages/*/; do
        name=$(basename "$dir")
        [ -f "$dir/package.json" ] || continue
        case "$added" in *" $name "*) ;; *) more="$more $name" ;; esac
    done
    [ -n "$more" ] || break
    for name in $more; do
        add "$name"
    done
done
