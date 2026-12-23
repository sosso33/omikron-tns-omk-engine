# The remaster's settings

This folder is a ready-made `--remaster` preset, without any pack:

```sh
cd engine && make play
build/omk-play /path/to/omikron ../tables --remaster ../remaster
```

`F10` switches between the original and the remaster in play. Every effect has
its own flag and `[Remaster]` key (`omk-play --help`, `omk.ini.example`), and
a specific one beats the preset: `--remaster ../remaster --mist 0`. Vulkan and
OpenGL ES draw it; the software renderer does not.

![Qalisar four ways](../docs/images/remaster-qalisar.png)

Left to right: the original; this folder alone; with the light maps (step 1
below); with the full pack.

## What is here

| file in `grades/` | what it does |
|---|---|
| `ANEKBAH.cube`, `JAUNPUR.cube`, `LAHOREH.cube`, `QALISAR.cube` | a colour grade per city (33³ LUT) |
| `map.txt` | sets that take another set's grade (Kay'l's flat takes Anekbah's) |
| `night.txt` | how much painted light stays under the emitters' lights |
| `lights.txt` | which textures cast light, how strongly, in what colour |
| `floors.txt` | which floors reflect |

The text files are meant to be edited: each opens with its own syntax. All
eight are OMK's own work, computed or written by hand, with no pixel of the
game in them. `python3 tools/omktexpack.py grades DIR --depth 1.2` writes the
same files again.

## Adding packs made from your own copy

The packs are derived from the game's art, so they are **never distributed**
and never committed: `omktexpack.py` refuses to write inside this repository.
Choose a folder outside it, and copy the settings there first:

```sh
R=~/omk-remaster                       # outside the repository
mkdir -p $R && cp -R remaster/grades $R/
(cd engine && make)                    # the pack tools
```

**1. The light maps** - the neons' glow and the light they cast. No upscaler
needed; a few minutes, about 5 MB:

```sh
python3 tools/omktexpack.py emissive $R/full/pack
```

**2. The fonts**, drawn finer where the text is enlarged. A few seconds:

```sh
python3 tools/omktexpack.py fonts $R
```

**3. The HD textures.** Needs
[realesrgan-ncnn-vulkan](https://github.com/xinntao/Real-ESRGAN/releases);
about 1 h 10 on an M3, and about 3 GB once compressed with its normal maps:

```sh
BIN=/path/to/realesrgan-ncnn-vulkan
python3 tools/omktexpack.py export    $R/full
python3 tools/omktexpack.py upscale   $R/full --bin $BIN
python3 tools/omktexpack.py build     $R/full
python3 tools/omktexpack.py materials $R/full/pack    # normal maps (relief)
python3 tools/omktexpack.py compress  $R/full/pack    # GPU formats: faster loads
```

`--match DECORS/Aapkayl.3DO` on `export` and `build` tries one set first.

**4. The interface and the intro films**, with the same upscaler (the films
need `ffmpeg` too):

```sh
python3 tools/omktexpack.py ui    $R --bin $BIN
python3 tools/omktexpack.py films $R --bin $BIN
```

Then play with `--remaster $R`, or put `dir = <that folder>` under
`[Remaster]` in `omk-saves/omk.ini`. Each step is optional: the preset uses
what it finds. How it all works, and what was tried, is in
[`todo/remaster.md`](../todo/remaster.md).
