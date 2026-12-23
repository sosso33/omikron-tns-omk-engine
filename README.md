# OMK — an open-source engine for *Omikron: The Nomad Soul*

OMK is a from-scratch C++20 reimplementation of the engine behind Quantic
Dream and Eidos's 1999 game, with the notes it is built on: what each of the
game's data formats is, and how that was established.

The game itself is not included: OMK reads the data files of **your own copy**.

![The original game and OMK on the same frame of dialogue 402](docs/images/original-vs-port-402.png)

*Left, the original game; right, OMK at the same moment.*

**Status.** Every major part of the game runs, and a new game plays from the
opening into the city. It is not finished: more of it has been measured than
played through. [`todo/play-test.md`](todo/play-test.md) lists what still
waits for a person to confirm it, and [`engine/README.md`](engine/README.md)
audits the port row by row.

## Play it

**1. Supply the game's data.** Put the data directory of your disc or GOG
install at `gamedata/`, or point `OMK_DATA` or `omk.conf` at it (copy
`omk.conf.example`; the viewer itself takes the path as its first argument).
It must hold `IAM/`, `MESHES/`, `SCPTDATA/`, `MORPH/`, `SOUND/` and the
engine's `Runtime.exe`.

**2. Build.** You need a C++20 compiler, plus SDL2 or SDL3; Vulkan and `glslc`
are optional. `./scripts/install-deps.sh` reports what is missing, and
`--install` adds it.

```sh
cd engine && make play
```

**3. Run.**

```sh
build/omk-play ../gamedata ../tables
```

| key | does |
|---|---|
| arrows, Shift | walk and turn, run |
| `ENTER` | advance a conversation, choose, confirm |
| `TAB` | open the sneak, Kay'l's device: inventory, memo, map, slider |
| any key / `ALT` | skip one intro film / all of them |
| `F10` / `F11` | original or remaster / full screen |

Pads work, and the options screen rebinds both. `omk-play --help` lists every
key and flag; [`omk.ini.example`](omk.ini.example) every setting.

**Saves** go to `omk-saves/GAMES`, in the original's format. Until that file
exists, the game's own `IAM/GAMES` is read. To share one file with the
original, name it: `--saves <game>/IAM/GAMES`. Back it up first; it is the
only file of the game's tree OMK will write.

## What works

* **The opening**: the films, the menus, the Kay'l intro and the arrival.
* **Adventure mode**: walking, jumping, swimming, the crowd and the traffic,
  day and night, rain and snow, doors and area changes.
* **Conversations and cutscenes**, with voices, lip movement and cameras.
* **The interface**: the sneak, the slider, shops, the MULTIPLAN, lifts and
  terminals, saving and loading, options.
* **Combat**: melee with the game's adaptive AI, and first-person shoot mode,
  with the Astaroth and Gandhar bosses.

<p>
<img src="docs/images/port-street.png" width="49%" alt="Anekbah's street in adventure mode">
<img src="docs/images/port-traffic.png" width="49%" alt="Traffic by the bank in Anekbah">
<img src="docs/images/port-astaroth.png" width="49%" alt="The Astaroth boss fight in shoot mode">
<img src="docs/images/port-fight.png" width="49%" alt="A melee fight">
</p>

## Better than 1999, if you ask

By default OMK draws what the original drew. Two optional tiers go further.

### Enhancements

`--enhance-all` adds anti-aliasing, better filtering, real shadows, per-pixel
lighting and sharper text. Supersampling (`--ssaa 4`) and 60 fps
(`--framerate 60 --smooth-anim`) are asked for by name. Each one, pictured
with its limits: [`docs/ENHANCEMENTS.md`](docs/ENHANCEMENTS.md).

### Remaster

The remaster changes the art direction as well: a colour grade per city,
glowing neons that light the street, reflecting water and floors, rain and
snow falling in the scene and wetting it, mist, ambient occlusion, rounder
characters, HD textures, fonts, interface and films.

![Qalisar: the original, the remaster without a pack, with light maps, with the full pack](docs/images/remaster-qalisar.png)

*Qalisar. From left to right: the original; the remaster as it comes; with the
light maps; with the full HD pack.*

**It works straight away**, with the settings in this repository:

```sh
build/omk-play ../gamedata ../tables --remaster ../remaster
```

The neons' glow and the HD art come from packs that **you generate from your
own copy**, since they derive from the game's art and cannot be distributed.
The light maps take a few minutes and no AI; the HD textures take about an
hour with Real-ESRGAN, and 3 GB. The steps are in
[`remaster/README.md`](remaster/README.md).

Every effect has its own switch, `F10` compares in play, and the options
screen has pages for all of it. It needs Vulkan or OpenGL ES; relief and
ambient occlusion are Vulkan only on the desktop.

## Platforms

| machine | state | remaster | more |
|---|---|---|---|
| **macOS** (Apple Silicon) | where OMK is developed | yes | |
| **Windows** | cross-compiled (`make windows-sdl && make windows`), run only under CrossOver so far | yes | [`engine/README.md`](engine/README.md#other-builds-and-portability) |
| **Linux** | never tried; reports welcome | | [`engine/README.md`](engine/README.md#other-builds-and-portability) |
| **PS Vita** | runs on the console, films to city | its own tier | [handoff](todo/handoff-vita-port.md), [libgxm](todo/gxm.md) |
| **Nintendo Switch** | runs on the console at 30 fps, GLES or deko3d | its own tier | [port](todo/switch-port.md), [deko3d](todo/deko3d.md) |
| **Meta Quest 2** | a prototype: immersive, 72 fps, Touch controllers | in each eye | [handoff](todo/handoff-quest-port.md) |
| **Nintendo 3DS** | runs on a New 3DS, with optional stereoscopic 3D | no | [handoff](todo/handoff-3ds-port.md) |
| **Classic Mac** (Mac OS 9, OS X 10.2–10.4) | runs on a real iBook G3 and iMac G3 | no | [handoff](todo/handoff-classic-mac.md) |

## Develop

`make` needs only a C++20 compiler, and every Python tool is standard library
only. SDL and Vulkan are optional.

```sh
cd engine && make && cd ..                     # the engine and every tool
engine/build/omk gamedata --tables tables      # boot it without a window

python3 tools/verify.py --list                 # the checks (about 690)
python3 tools/verify.py --only "engine: cull"  # one of them: everyday use
python3 tools/verify.py                        # the fast ones (about 250)
python3 tools/verify.py --slow --jobs 6        # all: about half an hour
```

A check whose inputs you have not supplied reports `skipped`; the exit code is
the number of failures.

**Viewers.** `omk-play ... --scene Aapkayl` flies through one set. Five web
viewers read the data directly, for dialogues, cutscenes, menus, models and
world scripts: `python3 tools/omkweb.py --port 8752`.

**The executable.** Two builds of the engine shipped, both named
`Runtime.exe`; every address here refers to the **no-CD** one. The tools find
it by size, so rename nothing. Some checks also read an IDA listing of it. A
disassembly derives from the game's binary, so none is distributed here: make
your own and set `OMK_ASM` and `OMK_CLEAN`, or let those checks skip.

**`gamedata/` is input.** Tools refuse to write into it. The one exception is
the save file, when you name it.

## Find your way

| where | what |
|---|---|
| [`docs/`](docs/) | the findings: file formats, the script VM, the game state, the interface, cutscenes |
| [`engine/`](engine/README.md) | the engine, its backends, and the audit of what is ported |
| [`remaster/`](remaster/README.md) | the remaster's settings, and how to make its packs |
| `tools/`, [`tables/`](tables/README.md) | Python readers, viewers and checks; tables lifted from the executable |
| [`docs/RECONSTRUCTION.md`](docs/RECONSTRUCTION.md) | the roadmap and the running log |
| [`docs/PRACTICE.md`](docs/PRACTICE.md) | the working rules, and in §6 the open questions with what is already ruled out |
| [`tutorial/`](tutorial/README.md) | a hands-on course |
| [`book/`](book/README.md), [`manual/`](manual/) | *How Omikron Works*, and an illustrated walkthrough; where they disagree with `docs/`, `docs/` is right |

## How this work is done

* **The data is for finding, the code is for confirming.** A layout is not
  established until a loader in the executable says so.
* **Checks must be able to fail.** The numbers in `docs/` are asserted by
  `verify.py`, and a check is shown to fail before it is trusted.
* **A value verified standing still is not verified moving.**
* **Look at it.** A person watching the game has caught errors that every
  check agreed with.
* **Record the dead ends.**

**OMK is written with heavy use of AI** (Claude, via Claude Code), and that is
why there is so much verification. A language model gives fluent, plausible
answers, and a wrong layout that happens to fit the bytes looks exactly like a
right one. So trust the evidence attached to a finding, not the confidence of
the prose. The sessions of the first fortnight are archived, wrong turns
included, in [`transcript/`](transcript/README.md).

## Licence

* **Code** (`tools/`, `engine/`, `scripts/`, `tables/`, `remaster/grades/`):
  [GPL-3.0-or-later](LICENSE).
* **Prose** (`docs/`, `todo/`, the READMEs and the rest):
  [CC-BY-4.0](docs/LICENSE).

[`LICENSING.md`](LICENSING.md) has the reasoning and the third-party list.

*Omikron: The Nomad Soul* is © Quantic Dream / Eidos Interactive. OMK is not
affiliated with or endorsed by either, distributes neither the game's data nor
a disassembly of it, and its licences cover only what OMK owns.
