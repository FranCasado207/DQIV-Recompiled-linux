#!/bin/bash
# Builds the game on Linux and writes dist/DragonQuestIV, with every resource
# packed inside: build.ps1's Linux counterpart (without the installer). The
# data comes from ROMandOBBfileHere the same way: the European DS ROM (.nds, or
# a .zip holding it) and, optionally, the Android version's .obb file.
set -euo pipefail
cd "$(dirname "$(readlink -f "$0")")"

fail() {
    echo "ERROR: $*" >&2
    exit 1
}
command -v cmake >/dev/null || fail "CMake 3.24 or later was not found"
command -v ninja >/dev/null || fail "Ninja was not found"
echo 'int main() {}' | ${CXX:-g++} -m32 -x c++ - -o /dev/null 2>/dev/null ||
    fail "the C++ compiler cannot build 32-bit programs (install the 32-bit libraries: lib32-gcc-libs, or g++-multilib)"

cmake --preset linux-game
cmake --build --preset linux-game --parallel
pack=./build-linux32/dqiv_pack
inbox=ROMandOBBfileHere
shopt -s nullglob nocaseglob

# The game's data, from the player's ROM.
if [[ ! -f assets/data/SOUND/sound_data.sdat ]]; then
    roms=("$inbox"/*.nds)
    unzipped=""
    if ((${#roms[@]} == 0)); then
        zips=("$inbox"/*.zip)
        if ((${#zips[@]})); then
            command -v unzip >/dev/null || fail "unzip was not found (or extract the ROM from its .zip yourself)"
            unzipped=build-linux32/rom
            rm -rf "$unzipped"
            unzip -q "${zips[0]}" -d "$unzipped"
            mapfile -t roms < <(find "$unzipped" -type f -iname '*.nds')
            ((${#roms[@]})) || fail "${zips[0]} contains no .nds ROM"
        fi
    fi
    ((${#roms[@]})) || fail "put your European Dragon Quest IV ROM (.nds, or a .zip holding it) in the $inbox folder, then build again"
    echo "Extracting the game's data from $(basename "${roms[0]}")"
    "$pack" --rom "${roms[0]}" assets || fail "ROM extraction failed"
    [[ -z $unzipped ]] || rm -rf "$unzipped"
fi

# HD sound, from the Android version's data file (optional).
if [[ ! -f assets/data/SOUND/MOBILE/snd_vol.dat ]]; then
    obbs=("$inbox"/*.obb)
    if ((${#obbs[@]})); then
        echo "Extracting the HD sound from $(basename "${obbs[0]}")"
        "$pack" --obb "${obbs[0]}" assets || fail "HD sound extraction failed"
    else
        echo "WARNING: no .obb file in $inbox: the game will use the DS sound." >&2
    fi
fi

mkdir -p dist
folders=(assets)
[[ -d addons ]] && folders+=(addons)
rm -f dist/DragonQuestIV.packing
"$pack" build-linux32/DragonQuestIV "${folders[@]}" dist/DragonQuestIV || fail "packaging failed"
# Never strip the packed game: its resources follow the program.
echo "Created dist/DragonQuestIV"
