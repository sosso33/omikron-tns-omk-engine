#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Lay out THE REMASTER FOR THE PS VITA in one folder to copy to the card
# (todo/remaster.md "The Vita's pack"):
#
#     scripts/vita-remaster.sh --pack VITA_PACK [--grades GRADES] [--films FILM_PACK]
#
#   VITA_PACK  the Vita's texture pack (`omktexpack.py vita ROOT --from PACK`:
#              <key>.bc1.ktx2 / .bc3.ktx2, and the light maps _e.bc4.ktx2)
#   GRADES     the city grades (<CITY>.cube, map.txt, night.txt)
#   FILM_PACK  the film pack (`omktexpack.py films`: <key>.mpg, MPEG-1)
#
# -> engine/build/vita-remaster/remaster/, to copy as ux0:data/omk/remaster/:
#
#   pack/pack.omkp   the whole pack in ONE archive (`texpack_tool packarchive`):
#                    the console opens a file in 15 ms and lists a folder of 440
#                    names in 90 (the bench's io line), so thousands of files
#                    would cost seconds. The light maps (_e) and the normal maps
#                    (_n) too, though no strength of the Vita's preset reads them
#                    yet: the card is copied once (the reader, 2026-12-18)
#   grades/          the .cube files and their two lists, as they are
#   films/<STEM>.mp4 each film pack's film re-encoded for the Vita's HARDWARE
#                    decoder (H.264 baseline, AAC), at 640x480 - twice the
#                    original each way; its YUV is converted on the CPU, a frame
#                    at 4x the original's pixels. Found by the ORIGINAL's key
#                    (`film_key`), so the data root must hold FLIS/.
#
# Copy it in BINARY mode (FileZilla treats files without an extension as text).
# READ-ONLY on the game data and on the packs: everything is written under
# engine/build/ (CLAUDE.md §1).
set -euo pipefail

here="$(cd "$(dirname "$0")/.." && pwd)"
out="$here/engine/build/vita-remaster/remaster"
pack="" grades="" films=""
while [ $# -gt 0 ]; do
    case "$1" in
        --pack) pack="$2"; shift 2 ;;
        --grades) grades="$2"; shift 2 ;;
        --films) films="$2"; shift 2 ;;
        *) echo "usage: $0 --pack VITA_PACK [--grades GRADES] [--films FILM_PACK]" >&2; exit 2 ;;
    esac
done
[ -d "$pack" ] || { echo "no Vita pack: --pack DIR (omktexpack.py vita)" >&2; exit 1; }
rm -rf "$out"
mkdir -p "$out/pack"

# THE PACK: every KTX2, through a folder of links, into one archive
make -s -C "$here/engine" build/texpack_tool
stage="$(mktemp -d)"
trap 'rm -rf "$stage"' EXIT
n=0
for f in "$pack"/*.ktx2; do
    [ -e "$f" ] || continue
    ln -s "$f" "$stage/$(basename "$f")"
    n=$((n + 1))
done
[ "$n" -gt 0 ] || { echo "no <key>.bc1.ktx2 / .bc3.ktx2 in $pack" >&2; exit 1; }
"$here/engine/build/texpack_tool" packarchive "$stage" "$out/pack/pack.omkp"
[ -f "$pack/exclude.txt" ] && cp "$pack/exclude.txt" "$out/pack/"

# THE GRADES
if [ -n "$grades" ]; then
    [ -d "$grades" ] || { echo "no grades folder $grades" >&2; exit 1; }
    mkdir -p "$out/grades"
    cp "$grades"/*.cube "$out/grades/"
    for t in map.txt night.txt; do [ -f "$grades/$t" ] && cp "$grades/$t" "$out/grades/"; done
    echo "grades: $(ls "$out/grades" | wc -l | tr -d ' ') files"
fi

# THE FILMS, by the original's key
if [ -n "$films" ]; then
    [ -d "$films" ] || { echo "no film pack $films" >&2; exit 1; }
    command -v ffmpeg >/dev/null || { echo "ffmpeg is needed" >&2; exit 1; }
    data="$(python3 "$here/tools/omkpaths.py" 2>/dev/null | awk '$1=="data" {print $3}')"
    [ -n "$data" ] || { echo "no data root - set it in omk.conf or \$OMK_DATA" >&2; exit 1; }
    mkdir -p "$out/films"
    for stem in EIDOS QUANTIC GAME; do
        src="$(find "$data" -maxdepth 2 -ipath "*/FLIS/$stem.mpg" | head -1)"
        [ -n "$src" ] || { echo "no FLIS/$stem.mpg under $data" >&2; exit 1; }
        key="$(python3 -c 'import sys; sys.path.insert(0, sys.argv[1]); import omktexpack; print(omktexpack.film_key(sys.argv[2]))' "$here/tools" "$src")"
        hd="$films/$key.mpg"
        [ -f "$hd" ] || { echo "$stem: no $key.mpg in $films - skipped (the original plays)"; continue; }
        ffmpeg -loglevel error -y -i "$hd" -vf scale=640:480:flags=lanczos \
            -c:v libx264 -profile:v baseline -level 3.0 -pix_fmt yuv420p -preset slow -crf 18 \
            -c:a aac -b:a 160k -ar 44100 -ac 2 -movflags +faststart "$out/films/$stem.mp4"
        printf '%-8s %s.mpg -> films/%s.mp4 (%s bytes)\n' "$stem" "$key" "$stem" \
            "$(stat -f %z "$out/films/$stem.mp4" 2>/dev/null || stat -c %s "$out/films/$stem.mp4")"
    done
fi
echo "copy $out to ux0:data/omk/remaster on the Vita (binary mode)"
