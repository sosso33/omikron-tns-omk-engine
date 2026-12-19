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
| G2 | the interface as an OVERLAY (GLES's / deko3d's planes): no readback when a HUD is up | |
| G3 | the GPU's poses (`posesBodies`), the depth tie (`drawsTie`) - the CPU's two biggest costs GLES already moved | |
| G4 | the texture pack: BC1/BC3 (`SCE_GXM_TEXTURE_FORMAT_UBC1/UBC3`, swizzled) WITH mip levels, laid out as libgxm reads them - the mips vitaGL got wrong | |
| G5 | the remaster: bloom and grade in the present, water, wet floors, the 3D rain, the mist (GLES's `_remaster.inl` passes in Cg) | |
| G6 | the bench: GPU time from the notifications, the frame's split, `--bench` lines | |

## What G1 does NOT do, and says so

Each answers "no" through the `Renderer` boundary, so the frontend does what
it does for a backend without it (`PORTING` A2): posing on the CPU, the tie on
the CPU, the mirror pass on the CPU, no overlay (a covered frame is read back
and composed), no pack textures, no remaster passes, no MSAA. A geometry past
`kMaxIndex` corners (2^19) is skipped with one line.

## Traps (from Rayman 3's port and the SDK)

* `sceGxmProgramParameterGetResourceIndex` gives an attribute's register;
  the stream's stride is the vertex's size.
* A colour surface read as a texture must be LINEAR, its stride a multiple of
  8 texels (960 is).
* The display callback runs on libgxm's thread: no frontend state there.
* THE CULL: libgxm reads the winding as GL does, before the viewport's Y
  flip - GL's BACK is `SCE_GXM_CULL_CW`. The screen-space reading (CCW)
  culled the fronts in Vita3K (the reader, 2026-12-19). `OMK_GXM_CULL_SIGN=-1`
  turns it round.
