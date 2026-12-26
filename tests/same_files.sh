#!/bin/sh
# Do two folders hold the same files? Empty folders do not count: archives and git leave them out, and the Studio
# makes a project's folders (scripts, tilesets, ...) whether or not something is in them.
#   same_files.sh A B             compares folder A with folder B
#   same_files.sh --projects A B  compares every A/*.kbproj with the one of the same name in B
set -u
each=""
[ "${1:-}" = --projects ] && { each=1; shift; }
[ $# -eq 2 ] && [ -d "$1" ] && [ -d "$2" ] || { echo "same_files: two folders are needed: $*" >&2; exit 2; }
T="$(mktemp -d)" || exit 2
trap 'rm -rf "$T"' EXIT
same() {
    rm -rf "$T/a" "$T/b"
    cp -R "$1" "$T/a" && cp -R "$2" "$T/b" || return 1
    chmod -R u+w "$T/a" "$T/b"
    find "$T/a" "$T/b" -depth -type d -exec rmdir {} \; 2>/dev/null   # rmdir only takes the empty ones
    mkdir -p "$T/a" "$T/b"
    (cd "$T" && diff -r a b) && return 0
    echo "same_files: a is $1, b is $2" >&2
    return 1
}
[ -z "$each" ] && { same "$1" "$2"; exit; }
n=0
for d in "$1"/*.kbproj; do
    [ -d "$d" ] || continue
    [ -d "$2/$(basename "$d")" ] || { echo "same_files: $2 has no $(basename "$d")" >&2; exit 1; }
    same "$d" "$2/$(basename "$d")" || exit 1
    n=$((n + 1))
done
[ $n -gt 0 ] || { echo "same_files: no projects in $1" >&2; exit 1; }
