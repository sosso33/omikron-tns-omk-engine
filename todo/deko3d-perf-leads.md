# deko3d - leads for a faster frame (2026-11-29)

A READING, not a measurement: every lead below comes from `todo/deko3d.md`,
`engine/backends/deko3d/dkrender.cpp` and the shaders
(`engine/backends/vulkan/shaders/`). Nothing was changed or run. The gains
given are ESTIMATES to be measured on the console; each lead says whether it
is read in the code or a hypothesis.

Where the frame stands (`todo/deko3d.md`): the GPU is the wall and it is
bound by the fragment shader (`OMK_DEKO_PROBE=1`, `fsq.frag` for every scene
draw: the walkway's remaster 27.9 -> 10.9 ms). So the leads that matter cut
the cost per pixel.

## The three to probe first

1. **The cull is a `discard` in the fragment shader** (`scene.frag:545`;
   `cullMode = DkFace_None`, `dkrender.cpp:1332`). Read in the code: back
   faces are rasterised and enter the shader, and EVERY module carries a
   `discard` (the cull, the water's plane, the cutout behind a uniform
   branch). Hypothesis: that keeps Maxwell from writing depth early.
   * Remedy: cull by the rasterizer's state (the runs are already split by
     cull value, `dkrender.cpp:1955-1974`), and compile modules with no
     `discard` at all for opaque, non-cutout draws outside the reflection's
     pass.
   * Touches every bench row, the original included.

2. **In mode 3 on a tiled frame the loop over `lg.count` yields nothing.**
   Read in the code: `litColour(..., pointsOnly = true)` walks up to 64 of
   the set's own lights only to skip each (`scene.frag:193-203`), because the
   point lights take 0 slots when tiled (`playremaster_draw.cpp:159`).
   * Hypothesis: this is the unexplained ~10 ms of "per-pixel, the lists
     empty" (24.7 against per-vertex's 14.7).
   * Probe: force `ub.count = 0` and read the GPU's time (the bodies come out
     wrong; only the time counts).

3. **EASU costs 6.36 ms**, so the upscale loses below ~x1.3. A low rung
   "hardware bilinear + RCAS" (the upscaled present without EASU is ~3.6 ms)
   would give the dynamic upscale factors x1.1-x1.3 that pay, in place of the
   jump native -> x1.10 at +6 ms. (Another session has uncommitted work on
   the dynamic upscale in `dkrender.cpp` / `playgpu_deko.cpp`: same code.)

## The scene's fragment shader, further

* **The tile lookup** (`scene.frag:226-240`): a non-constant integer division
  a pixel (`fc / tileSize`, which `uam` lowers to floats), a `log()` a pixel
  for the depth slice, `sqrt(d2)` written three times in `pointLit`. A
  power-of-two tile size makes the division a shift.
* **`textureSize` and divisions a pixel in every module**, the original's
  included (`scene.frag:546-547`, then `vUV / texels` at each read). Push
  `1 / texels` from the CPU. Risk: 1 LSB at texel borders under the nearest
  sampler - to be proven byte for byte.
* **The shimmer**: a 32-float table and integer arithmetic in every module
  (`scene.frag:581-590`), for 233 meshes. A "no shimmer" variant bit, or a
  32x1 texture. What `uam` makes of the table is NOT read.
* **A depth pre-pass for per-pixel frames**: the order is by material, not
  front to back. Measure the overdraw first with `DkCounter_SamplesPassed`
  (already used for the second level's test).
* **fp16 for the loop** (open in `todo/deko3d.md`): doubtful - Maxwell
  probably has no double rate in half precision. Check before spending time.

## The reflections (5 to 11 ms)

* The water's plane is cut by a `discard` (`scene.frag:558`): a hardware clip
  plane (`gl_ClipDistance`) would not shade those fragments.
* The water's reflection is drawn at the whole size (10.7 ms at the canal)
  where the floors' is at half.
* The ~400 draws: the 1x1-scissor probe on this pass alone, to tell fill from
  draws / vertices.
* Options that change the picture: variants with no PCF and no mist in the
  reflected pass; the reflection refreshed every other frame.

## The full-screen passes

* **`post_comp` and the present's dither in one pass** when there is no
  upscale (0.85 + 1.14 ms today: two fills and a barrier); estimated 0.5-1 ms.
* **The glow, 1.64 ms**: 21-tap blurs -> 11 bilinear taps (no longer the same
  bytes), lighter targets than RGBA16F.
* **The present, 1.14 ms**: a 4x4 Bayer TEXTURE as GLES's was not tried (only
  the no-integer module was, and it was slower).
* **The overlay**: 2.7 MB copied every frame with a HUD (6.2 MB at 1080p)
  behind a full barrier (`dkrender.cpp:2063-2076`). Send the planes only when
  they changed. Not in the bench's figures - to be measured in play.

## The platform

* **The handheld GPU clock**: no `apm*` call found in `engine/backends/` or
  `engine/src/`. From memory, commercial games ask 384 MHz in place of 307
  through `apmSetPerformanceConfiguration`, about +25% on a GPU-bound frame;
  the configuration ids to be checked on switchbrew, the cost is battery.
* **Docked**: never measured. The clock is x2.5 but 1080p is x2.25 the
  pixels, so the remaster will be hardly more at ease there than handheld.
* **The target**: the reader's `omk.ini` holds `framerate = 60` and
  `upscale = 1`, where the per-pixel tier is priced at 30 fps (28.7 ms).

## The CPU (secondary while the GPU is the wall)

* `submitOne`: two `chrono::now()` a draw, `BindTexture` and `BindVtxBuffer`
  with no deduplication (the submit is ~0.4 ms).
* Mapped shadows: cull the casters to the slab in the frontend (already noted
  in `todo/deko3d.md` D4d; serves every backend).
