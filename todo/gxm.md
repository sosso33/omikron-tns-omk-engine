# libgxm - the Vita's native GPU backend

The reader's call of 2026-12-19 (*"fais le backend libgxm entier"*), after
the GLES path through vitaGL reached its limits on the console: compressed
textures with mip levels drew ANOTHER run's memory (street textures in the
restaurant, `vita-port.md` "the mips"), vitaGL's compiler / cache / link each
crashed once (three patches in `scripts/vita-vitagl-patch.py`), per-pixel
lighting crashed in its link, and its `glCopyTexSubImage2D` is a readback.
The CPU is now the limit (11-20 ms a frame, `vita-port.md` "the bench"), and
vitaGL's own work - state tracking, its own shader patching, its GL emulation
- is CPU spent on the game's thread. Rayman 3's port (the reader's own,
`port/render/gxm/`) runs at 60 fps on libgxm directly, mipmapped.

The model is **deko3d** (`todo/deko3d.md`): a backend that owns its memory and
its frames, with the frontend glue of `playgpu_deko.cpp`. The SHADING is
GLES's (`backends/gles/glesrender.cpp`), transcribed into Cg - the same
vertex, the same arithmetic, so the picture is the GLES backend's.

## What libgxm is, against GLES and Vulkan

| GLES (vitaGL) | libgxm (`backends/gxm/gxmrender.cpp`) |
|---|---|
| `glGenBuffers`, driver memory | `sceKernelAllocMemBlock` + `sceGxmMapMemory`: a CDRAM pool (targets, textures) and an uncached main pool (vertices, indices), cut first-fit; a freed block waits for the frames that may read it |
| GLSL compiled by vitaGL through libshacccg | Cg compiled by libshacccg directly (`compileCg`), `.gxp` cached in `ux0:data/omk/gxm/` |
| `glUseProgram`, `glBlendFunc` | a vertex program per attribute layout, a FRAGMENT program per (variant, blend) from the shader patcher |
| `glClear` | none: the depth's background value (force-load off), the colour from a quad |
| `glDrawArrays` | `sceGxmDraw` needs indices: one shared sequence 0, 1, 2... |
| GL's -1..1 depth, Y up | 0..1 depth (the projection's depth row folded: `(r2 + r3) / 2`), the viewport's negative Y scale |
| `SDL_GL_SwapWindow` | three display buffers, `sceGxmDisplayQueueAddEntry`, a notification a frame |

## Steps

| step | what | state |
|---|---|---|
| G0 | the build: `-DOMK_VITA_GXM=ON`, `make vita-gxm` (title OMKE00004), no vitaGL linked; IME and films without vitaGL | written 2026-12-19 |
| G1 | first light: the scene (cutout, fog, grey, shimmer, the three blends, the per-run cull), the texture pool (RGBA8 linear, keyed), the present (GLES's light 565 dither) of the world and of a composed surface, `readback`, the IME's frame | written 2026-12-19, to try in Vita3K |
| G2 | the interface as an OVERLAY (GLES's / deko3d's planes): the CPU's frame C (565) and its M (8 bits) blended `C + world * M` (ONE, SRC_ALPHA) over the world in the present's scene - no readback when a HUD is up | written 2026-12-19; SEEN ON THE CONSOLE the same day: the texts right (the reader) |
| G3 | the GPU's poses (`posesBodies`, `kPosedVert` in Cg: 32 slots, 8 lights, the body light's tint) and the depth tie settled once (`bakeDepthTie`: losers' phase -8192, drawn two 16-bit window steps back) | written 2026-12-19; Vita3K's bench: pedestrians/traffic 4.5 -> 0.8 ms, main pool 18 -> 8 MB |
| G4 | the texture pack: BC1/BC3 (UBC1/UBC3) and the light maps' BC4 (UBC4), SWIZZLED ON THE CPU, synchronously, WITH their mip chain (`OMK_GXM_PACK_MIPS=N` caps it) | written 2026-12-19; Vita3K: 31 of 35 from the pack, the switch to the original re-uploads. ON THE CONSOLE (the reader, 2026-12-19): **no wrong texture in the remaster mode** with the whole mip chain - vitaGL's bug (`vita-port.md` "the mips") does not come back, which supports the queued-transfer reading |
| G5 | the remaster: bloom (the light map in alpha, down/blur at a quarter, screen-blended in the present), the city grade (LUT in the present), the mist, the body light, the WATER variant (wet film, puddles, trickles, ripples, streaks, the reflection, veils, dust, wet bodies, snow) and the reflection's pass (`drawWaterScene`, the floors' at half size) | written 2026-12-19; the remaster step runs in Vita3K; the RAIN step loses Vita3K's Vulkan device - and so does the GLES build's, the same step: the emulator's limit. ON THE CONSOLE (the reader): the game "globally smoother, above all in the remaster mode" - vitaGL's big stutters there gone, the frame "relatively fluid"; the rain not seen yet. Not measured: G6 |
| G6 | the bench: `OMK_GLES_GPU_WAIT=1` read here with GLES's meaning (`sceGxmFinish` after the present's scene, timed: the step's "GPU wait"), and a "drawn with" line a step (`benchNote`): draws, their CPU time, the frame in flight's slot waited for (the GPU behind), the vertices uploaded, the pools. The SAME plan (`ux0:data/omk/bench/plan.txt`) runs under both titles - each keeps its own `state-<tag>.txt` and `NN-<tag>.txt` - so `tools/bench_compare.py` lays OMKE00001 (GLES) beside OMKE00004 (libgxm) | written 2026-12-21; Vita3K: the step lines and the wait read (emulator numbers) |

## What is NOT done yet

* `drawTwoReflections` (the second reflecting level) and `secondLevelSeen`: no.
* The dust's and veils' SCREEN pass (GLES's `remasterDustPass`, once a pixel):
  here they are drawn per draw, as GLES does without it - more fragment work.
* The emitters' per-pixel lights, the relief, the AO, the upscale, MSAA: no
  (`takes()` says which; GLES refuses the per-pixel ones on the Vita too).
* The bench's GPU time (G6).

## What G1 did NOT do, and said so

Each answers "no" through the `Renderer` boundary, so the frontend does what
it does for a backend without it (`PORTING` A2): posing on the CPU, the tie on
the CPU, the mirror pass on the CPU, no overlay (a covered frame is read back
and composed), no pack textures, no remaster passes, no MSAA. A geometry past
`kMaxIndex` corners (2^19) is skipped with one line.

## Traps (from Rayman 3's port and the SDK)

* LOAD libshacccg BEFORE the pools: its `module_start` takes main memory
  (0x80024302 once the pool had it), and the render target wants some too -
  the main pool is the largest granted minus 8 MB.
* The SDK's SDL2 is vitaGL's: `vglstub_vita.cpp` satisfies its GL names.
* Vita3K cannot be the judge of the heaviest frames: the rain step's 14 KB
  fragment programs lose its Vulkan device (MoltenVK), GLES's as much.

* `sceGxmProgramParameterGetResourceIndex` gives an attribute's register;
  the stream's stride is the vertex's size.
* A colour surface read as a texture must be LINEAR, its stride a multiple of
  8 texels (960 is).
* The display callback runs on libgxm's thread: no frontend state there.
* THE CULL: libgxm reads the winding as GL does, before the viewport's Y
  flip - GL's BACK is `SCE_GXM_CULL_CW`. The screen-space reading (CCW)
  culled the fronts in Vita3K (the reader, 2026-12-19). `OMK_GXM_CULL_SIGN=-1`
  turns it round.
