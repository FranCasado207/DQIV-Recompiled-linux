#!/bin/bash
# Compiler launcher for one DS overlay's sources (cmake/NativeOverlays.cmake):
# compiles, then moves the object's writable data and constructors to sections
# of its own, which pc::NitroOverlays restores and runs at every load, and
# sends its destructor registrations to the overlay.
#   overlay-compile.sh ID OBJCOPY READELF compiler arguments...
set -euo pipefail
id=$1 objcopy=$2 readelf=$3
shift 3
"$@"
object=""
previous=""
for argument in "$@"; do
    [[ $previous == -o ]] && object=$argument
    previous=$argument
done
[[ -n $object ]] || exit 0

# "name flags" of every section.
sections() {
    "$readelf" -S -W "$object" | sed -n 's/^ *\[ *[0-9]*\] \([^ ]\+\) \+[A-Z_]\+ \+[0-9a-f]\+ [0-9a-f]\+ [0-9a-f]\+ [0-9a-f]\+ \+\([A-Za-z]*\) .*/\1 \2/p'
}

arguments=(--redefine-sym "__cxa_atexit=pcOverlayExit$id")
declare -A renamed=()
while read -r name flags; do
    case $name in
    .data | .data.*) target=dqiv_ov${id}_data ;;
    .bss | .bss.*) target=dqiv_ov${id}_bss ;;
    .init_array | .init_array.*) target=dqiv_ov${id}_init ;;
    *) continue ;;
    esac
    [[ -n ${renamed[$name]:-} ]] && continue
    renamed[$name]=1
    arguments+=(--rename-section "$name=$target")
done < <(sections)
"$objcopy" "${arguments[@]}" "$object"

# Nothing writable may stay outside them: it would keep its value across loads.
left=$(sections | awk -v prefix="dqiv_ov${id}_" '$2 ~ /W/ && index($1, prefix) != 1 { print $1 }')
if [[ -n $left ]]; then
    echo "overlay $id: writable sections outside the overlay in $object: $left" >&2
    rm -f "$object"
    exit 1
fi
