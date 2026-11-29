# deko3d - the Switch's native GPU backend

The reader's call of 2026-11-27 (*"passe sur deko3d"*), after the GLES path
through Mesa reached the Switch's floor: the remaster's rain at GPU 14.3 ms,
its frames still missing the refresh with what is left PAST the GPU timer
(the swap, Mesa's own work - `switch-port.md`, "THE REMASTER'S 3D RAIN, ITS
VEILS"). The plan of 2026-11-26 already said how: **deko3d starts from the
VULKAN backend** (it is Vulkan-shaped, and that one has the remaster and the
tiled lights), and every reordering of passes the Vulkan backend deferred
(the dust once a pixel, `switch-port.md` "VULKAN'S DUST") goes in here.

## What deko3d is, against Vulkan

| Vulkan (`backends/vulkan/vkrender.cpp`) | deko3d (`backends/deko3d/`) |
|---|---|
| instance, physical device, queue family | `dk::Device` + one `dk::Queue` (graphics) |
| `VkDeviceMemory`, memory types | `dk::MemBlock`: CpuUncached/GpuCached (buffers, uniforms), Image, Code (shaders) - a GPU address each |
| pipelines (one per blend x variant) | NONE: state objects (rasterizer, colour, blend, depth-stencil) bound in the command list, per draw if need be |
| descriptor sets | per-stage bindings: a UBO / SSBO by GPU address, a texture by `dkMakeTextureHandle(image, sampler)` into descriptor arrays |
| push constants (128 bytes) | `pushConstants`: a UNIFORM BUFFER written inline in the command list |
| render passes, subpasses, barriers | `bindRenderTargets`, `barrier(...)` |
| `VkSwapchainKHR` on an SDL surface | `dk::Swapchain` on libnx's `nwindowGetDefault()` |
| SPIR-V through glslc | DKSH through `uam` (Mesa's GLSL front end) |

The device is made with **DepthZeroToOne | OriginUpperLeft | YAxisPointsDown**,
Vulkan's conventions, so `scene.vert`'s matrix and `kCullSign` carry over
unchanged.

## The shaders: Vulkan's, translated (D0, DONE 2026-11-27)

`backends/deko3d/dkshaders.py` rewrites each `backends/vulkan/shaders/*`
file for `uam`, every rewrite ASSERTED: the push block -> uniform buffer 0
(std140, which lays out every block here exactly as std430 - the script
refuses an array or a struct in one); `set = S, binding = B` -> `binding =
S*6+B` (deko3d binds per stage and kind, 16 buffers); `gl_VertexIndex` ->
`gl_VertexID`; `#include` inlined (FSR's headers); `-D` written after
`#version`. All 14 modules (the scene's four fragment variants, the AO's two)
compile. `-DOMK_DEKO3D=ON` builds them into the NRO's romfs
(`romfs:/shaders/*.dksh`).

**Open: `uam` lowers a non-constant integer `/` and `%` to FLOAT with a
warning ("loss of precision")** - in `present.frag` (`divTrunc`, the
supersample's average), `under.frag` (the cloud's nearest scale, which the
CPU's `blt` reproduces EXACTLY and `OMK_VERIFY_GPU_CLOUD` compares bit for
bit) and the tiled lights' cell index. Judged on the console by those
verifies; if they differ, an exact integer quotient (a float estimate
corrected by one multiply each way) goes into the shared shaders.

## SDL without a window

devkitPro's SDL2 (`libSDL2.a`, read from its object code 2026-11-27 -
the source pages answered 404): `SWITCH_VideoInit` touches no `NWindow`
(it adds the display, starts psm and the touch / keyboard / mouse / swkbd
readers), but `SWITCH_CreateWindow` refuses without EGL ("EGL not
initialized") and ALWAYS puts an EGL surface on `nwindowGetDefault()` - the
window deko3d's swapchain must own. So under deko3d SDL's video is started
for its input and its `appletMainLoop` (in `SWITCH_PumpEvents`) and NO SDL
window is made. Pads come through the game controller as before. Lost:
`SWITCH_PollTouch` (and mouse, keyboard) send nothing without a FOCUS window
(`cbz` on `SDL_GetFocusWindow`) - so the touch screen is read by the deko
frontend from libnx (`hidGetTouchScreenStates`) and pushed as SDL events
(D3); the dock's resize (`SWITCH_PumpEvents` -> `SDL_SetWindowSize`) is the
backend's own to follow (D3).

## Steps

* **D0 - the shaders.** DONE (above).
* **D1 - first light, the original's picture.** `dkrender.cpp`: the device,
  a 1280x720 swapchain, the memory (a few large blocks, sub-allocated), the
  textures (the pool as Vulkan's `poolTextures`), the geometry's vertex
  buffers, the scene pass (`scene.vert` / `scene.frag`, the three blends, the
  cutout, the cull, the fog; set 1 and the pose buffer bound to stand-ins),
  `readback`, and the present (`present.frag`, the dither and the 565
  expansion) of the world and of a CPU-composed `Surface`.
  `playgpu_deko.cpp` the frontend, `make switch-deko` its NRO beside the
  GLES one. Judged on the console: Anekbah's street and a menu.
  **2026-11-27: BUILT, not yet run on the console** - `make switch-deko`
  links the NRO (11.3 MB, the 14 modules in its romfs) and `make switch`
  (GLES) still builds beside it; both files first type-checked clean on the
  Mac (`clang++ -fsyntax-only -Wall -Wextra` against the image's own
  `deko3d.h` and SDL2's headers). (A first build stopped on the external
  drive being full - the colima VM's writes failed, "Input/output error".)
  The layouts both backends fill moved, unchanged, into
  `backends/vulkan/shaderblocks.h` (the Vulkan viewer rebuilt on it).
  **ON THE CONSOLE, 2026-11-27 (the reader: "le jeu tourne normalement"):**
  the films, the menus and the game drawn by deko3d - the picture the right
  way up, the rooms not inside out (`kCullSign` 1 as reasoned), the textures
  in place, the pads answering with no SDL window. The remaster not drawn,
  as D1 intends (`takes` names the texture filter alone).
  * **The first run went BLACK and silent at the first present**: the
    frame's fence, signalled on the QUEUE after `dkQueuePresentImage`
    (`dkQueueSignalFence`), never signalled - the release library waited on
    it for ever; with a 2 s bounded wait (the debug build's trace) every
    frame took 2 s and the menu crawled. Signalled INSIDE the frame's command
    list instead (`dkCmdBufSignalFence`, as deko3d's own samples,
    `CCmdMemRing::end`), every fence came back 0. The trace
    (`OMK_DEKO_TRACE=N`, the first N presents step by step) and the bounded
    wait stay.
  * **Not yet a measurement**: Anekbah's street at 31-34 ms `sim+draw` (a
    60-frame mean) with the reader's `all = max` - against GLES's 34.9 for
    the original there with the enhancements (`switch-port.md`, the second
    sweep). Not comparable yet: deko3d's DEBUG library validates every call,
    the bodies are posed on the CPU, one frame at a time, no MSAA, no
    trilinear. The films drop two frames of three to keep up with the sound
    (EIDOS 71 in 2.9 s): a surface is expanded 565 -> RGBA on one core into
    uncached memory and copied, a frame waiting for the one before.
  * `OMK_DEKO_CLEAR=1`, an instrument: the swapchain image cleared MAGENTA
    under the present pass (seen magenta: the images reach the screen and the
    pass draws nothing).
* **D2 - the Switch's frame as GLES draws it** (first: the RELEASE library
  for a measurement, `-DOMK_DEKO3D_DEBUG=OFF`, and the GPU timer).

  **MEASURED 2026-11-27** (the console, Anekbah's street, `save-appart`,
  `--bench` with `OMK_BENCH_STEPS=original|original, enhancements off` -
  steps chosen by NAME now, `|`-separated): **GLES** work 16.6 ms (the
  refresh's floor), GPU **8.5**, either step. **deko3d** work 31.9, GPU
  **22.7**. The GPU timer (`gpuFrameMs`): four `DkCounter_Timestamp`
  reports, the scene's list and the present's, the swapchain wait between
  them left out; each report 16 bytes, the timestamp its SECOND word (read
  on the console, not assumed). `OMK_DEKO_PROBE` (via `OMK_BENCH_VARY`), the
  GPU time with one part taken away: a trivial fragment shader 13.1; no
  pixel (1x1 scissor) 12.5; no cutout-shader switch 23.1; one push a draw
  22.9; a ring of uniform blocks instead of `pushConstants` 22.7; **NO DRAW
  AT ALL 12.3**; no pixel nor state change 12.5. ~88 draws, ~25,000 vertices
  a frame (`dekoTakeCounts`) - GLES draws 86. So a FIXED 12 ms a frame, and
  `OMK_DEKO_LADDER` (a timestamp at each rung) put it in the PRESENT PASS's
  draw: 12.05 ms (the clears 0.31, the barrier 0.3, the state 0.01).
  **The cause: thirteen integer divisions in `present.frag`.** Maxwell has
  no integer divide and `uam` made each a long sequence a pixel (the menus'
  RAW path, fewer of them, presented in 3 ms). Every divisor there is a
  constant or a power of two: each is now a shift or a multiply, exact over
  its domain (`a / 255 = (a*257 + 257) >> 16` for 0..65535, checked
  exhaustively; the Bayer table its bits) - in the SHARED shader, Vulkan's
  result bit for bit the same. The present 12.05 -> **2.73 ms**; deko3d's
  GPU 22.7 -> **13.3**, the work 31.9 -> 22.4. What is left: the scene's
  fragment shader (~9.5 ms: Vulkan's, every remaster feature behind uniform
  branches, 49 registers - `scene.vert` 22), and the CPU waiting for the
  GPU (one frame in flight: "submit" 16 ms). Both are next.
* **THE RELAUNCH CRASH** (2026-11-27, the reader: *"crash au lancement"*):
  the launch after a `--bench` run that RETURNED crashed in
  `dkDeviceCreate` -> `nvInitialize` -> `tmemCreate`'s memset (a data abort
  at 0x752f3f7000, in the heap - Atmosphère's report symbolised with the
  build's ELF). hbloader loads the next program into the SAME process, and a
  device never destroyed keeps nvservices' transfer memory, whose pages
  inside the next program's heap stay locked. The frontend never deletes
  its renderer (GLES needs nothing: `SDL_Quit` closes EGL), so
  `playgpu_deko.cpp` closes the device in `gpuFinishReport` (the run's end,
  said in the log: "the device closed at the run's end (57.7 ms)"), a static
  owner beside it for another exit. The relaunch then came up and ran.
* **`tools/switch_link.py` sent EVERY NRO to `omk/omk.nro`**: its program
  arguments were a `REMAINDER` positional after `nro`, which swallowed
  `--path` and `--log` given after it (they reached the game). Fixed: the
  program's arguments are what follows `--`, split off before parsing. The
  GLES `omk.nro` was put back on the card.

* **THE ORIGINAL'S MODULE** (2026-11-27): `scene.frag` `-DOMK_ORIGINAL`
  (and with OMK_LATE_DEPTH, the cutout's) leaves out every block a draw
  with no per-pixel light, no water or wet bit and no bloom, in a frame with
  no mist, dust or veil (and no mapped shadow - not drawn here yet), would
  run as a no-op of the full shader: the game's own shading is what is left
  (the cull, the cutout, the shimmer, the grey bank, the fog). 2 KB and 9
  registers against 26 KB and 49. Vulkan never defines it: its four
  `scene.frag` modules are byte-identical (glslc before and after). The
  street: 88 of 88 draws take it; the scene's GPU 9.8 -> 3.5 ms. The A/B on
  the console (`OMK_DEKO_FULL=0,1` through `OMK_BENCH_VARY`; read by
  `envOn` - `envFlag` is "set", and `=0` is set: the first A/B drew the
  full shader on both sides): GPU **6.6 ms** against 13.5 - GLES 8.5.
* **TWO FRAMES IN FLIGHT** (`OMK_DEKO_SLOTS`, default 2): a slot holds a
  frame's command memory, fence, timestamps, surface staging and retired
  buffers; a frame waits for its slot's LAST frame alone. A geometry's
  changed contents go into a NEW buffer, the old one freed when its slot
  comes round (a frame in flight may still read it - the bodies posed on the
  CPU change every frame). With the full shader the street's work went 22.4
  -> 16.1 ms (the GPU the same, 13.5); with the original's module 16.1 ->
  **15.5 ms** (65 fps unpaced), GPU 6.6. The reader, on the picture of those runs:
  *"je n'ai pas tout regardé, mais je n'ai pas vu de problèmes"*.
* **THE CPU'S SUBMIT, MEASURED** (`deko3d CPU` in the 60-frame report: the
  slot's fence waited, the submit, its vertex uploads): 8.9 ms a frame, of
  it 23 uploads of 7.5 MB in 8.6 ms - NOT the bodies (the suspect): the
  whole of Anekbah's set re-sent each frame for its moving meshes, where
  GLES sends ~72 KB (`dirtyCorners`). With frames in flight a buffer may
  not be written in place, and Vulkan's copy-on-write (a second buffer, the
  first COPIED into it) would read 7 MB of CPU-uncached memory back here.
  So a static geometry keeps one buffer, and one whose contents change gets
  ONE COPY A SLOT, each keeping the union of the `dirtyCorners` it missed
  (`pending`) - or `whole` after a revision without them, or past a quarter
  of the corners: a frame writes its own slot's copy alone, and only what
  changed. Submit 8.9 -> **1.6 ms** (1.3 MB a frame left: the bodies posed
  on the CPU, whole). The reader on that run: *"il n'y avait que les piétons comme
  objet mobile dans la scène de tests, pas de problèmes vu"*; and then,
  checked on purpose: *"door are corrects"* - the copies' `pending` corners
  draw a door moving as it should.
* **WHERE THE STREET STANDS** (the original, enhancements off, two frames
  in flight, 2026-11-27): deko3d **work 8.2 ms (122 fps unpaced), GPU 7.2,
  submit 2.0** - GLES 16.6 (the refresh's floor: its swap waits), GPU 8.5,
  submit 1.3. This morning deko3d was 31.9 / 22.7. Left on the CPU's side:
  `pedestrians, traffic` 2.7, the bodies posed on the CPU (D3: on the GPU).

* **THE BODIES POSED ON THE GPU** (2026-11-27, D3's item done early - the
  reader's *"do the two optimizations"*): Vulkan's pose block word for word
  (a header, 32 lights, three vec4 an affine, the body light's tint) in the
  SLOT's pose buffer (2 MB, the CPU writes it each frame), bound at storage
  buffer 12 (`scene.vert` set 2) per posed draw; the draw's corners are its
  REST corners, static, uploaded once. A body past the buffer is posed on
  the CPU (`cpuPose`, Vulkan's). The street (the original, enhancements off):
  work 8.5 ms (118 fps), GPU 7.0; `pedestrians, traffic` 2.7 -> **0.7 ms**;
  the uploads 1.3 MB -> 0.1 MB a frame, the submit 1.6 -> 0.4 ms - the CPU
  now waits ~3.8 ms for the GPU, the GPU the frame's wall again.
* **THE INTERFACE AS AN OVERLAY** (2026-11-27, the rest of D2): GLES's and
  GL1's planes - `resolveOverlayPlanes` leaves C (the CPU's 565 frame, its
  world pixels the KEY) and M - laid over the world the present pass just
  drew, `C + world * M`, the colour fade over all (`backends/deko3d/shaders/
  overlay.frag`, deko3d's own module, its CMake row `deko/overlay.frag`). C
  is read as its 565 WORDS (R16_UINT) and widened by replication, not by a
  UNORM read. The planes go up from the slot's staging each frame (2.7 MB,
  behind a full barrier: the last frame's overlay read the same images). A
  frame with a HUD, a subtitle, a conversation or an open screen then needs
  no readback. The reader's session in Anekbah: whole runs of frames through
  it (up to 60 of 60), none refused, the device closed at the end (41146
  frames). The reader on both, posed bodies and overlay: *"Tout était
  bon"*.

  The rest of D2: the interface as OVERLAY
  planes over the GPU world (`glesPresentOverlay`'s C/M planes and fade -
  Vulkan reads back instead), the cloud under the menus (`under.frag`),
  frames in flight, the GPU timer (`dkCmdBufReportCounter` timestamps ->
  `gpuFrameMs`, so `--bench` compares GLES and deko3d).
* **D3 - the platform**: touch from libnx, docked 1920x1080 / handheld
  1280x720 (the swapchain remade on the operation mode), the posed bodies on
  the GPU (set 2), the depth tie baked.
  * **THE DOCK, DONE 2026-11-28** (the reader's *"fais D3 et D5"*). The
    frontend asks the device once a frame (`Frontend::displayModeSize`;
    `SdlFrontend`'s, `__SWITCH__` only): libnx's operation mode, kept up to
    date by `appletMainLoop` inside SDL's pump. On a change it asks for the
    new mode's size (1920x1080 docked, 1280x720 handheld - the launch's
    own, `switch_main.cpp`) through options row 2's door (`pendingDisplay`,
    `playframe_input_parts.cpp`): the framebuffer, the interface's scale and
    the GPU target remade between frames. A size set by hand (`--res` in
    `args.txt`) is KEPT - the compositor scales it. On deko3d `gpuResize` ->
    `DekoRenderer::resize`: the queue idle, then every image of the frame's
    size and the swapchain destroyed and made again on the same `NWindow`
    (`makeTargets` / `freeTargets`, split out of `init`; deko3d's own
    examples answer a mode change the same way); the reflection's and the
    post-pass's images made again at their next use; textures, geometry,
    shaders kept; the swap interval carried over. The GLES build takes the
    same door (its own `init` at the new size, SDL's window resized) - NOT
    yet tried on the console.
  * **THE READER'S REPORT (2026-11-28)**: docked, the OUTPUT went to 1080p
    but the RENDER stayed 720p - and choosing a resolution in the sneak's
    options after docking made the difference plain. The NRO played was
    most likely the card's GLES `omk/omk.nro`, from before this work (the
    bench that would have replaced it never started); and under GLES the
    preset's x1.5 upscale draws a 1080p frame from 1280x720 by design
    (`switch-port.md` "DOCKED"). Either way the size was the launch's.
  * **ROW 2's `Auto` (the reader's ask, same day)**: *"in the graphics
    options, default configuration, a 720p/1080p resolution that changes
    with the mode"*. On a device with a size of its own
    (`Frontend::deviceDisplay` - the Switch's, from the operation mode)
    options row 2 lists `Auto (720p / 1080p)` first, then 1280x720,
    1920x1080 and the 4:3 960x720. `Auto` is the DEFAULT and follows the
    dock (the frame remade between frames, as above); a size chosen there
    holds the frame. The choice goes to the config as `[OMK] resolution =
    auto|WxH` - the save header's `+12`/`+14` cannot carry it, every save
    there holds the size that RAN. `switch_main.cpp` no longer passes
    `--res`, so the row's choice is what starts; `--res` in `args.txt`
    still beats it. The `Auto` label has no size: `OptionsMenu` reads it as
    0x0, which the host (`playframe_modes_parts.cpp`, row 2) takes as
    "follow the device"; the block keeps the size that runs.
    Tried on the console (handheld, `OMK_SWITCH_FAKE_DOCK=90`, Jaunpur's
    canal, the card's `omk.ini`): deko3d and GLES both started `Auto` at
    1280x720 and went to 1920x1080 at the flip (deko3d in 96 ms), the
    frame-150 captures whole at 1920x1080 - GLES's world target remade by
    the same door, its first resize on the console; with a config saying
    `resolution = 1280x720` both held 1280x720 through the flip, 150 of
    150 frames. The menu row itself, and a real dock, are the reader's to
    try.
  * **Tried without docking**: `OMK_SWITCH_FAKE_DOCK=N` takes the mode as
    flipped from the Nth ask (one a frame) to the 2Nth. Jaunpur's canal (remaster,
    water), N = 90: 1280x720 -> 1920x1080 in 91-103 ms, back in 157 ms; the
    images heap 73.2 MB used at 1080p, 40.8 MB back at 720p (the 1080p
    targets freed); 300 of 300 frames presented, the device closed clean.
    Captures at 1080p (frame 150) and back at 720p (frame 300): the
    picture whole, the water's reflection and the glow at the new size
    (the glow 480x270). At 1080p on the HANDHELD clock the slot's fence
    waited 42 ms against 22 at 720p (2.25x the pixels); docked the GPU
    clocks ~2x - the real dock is the reader's to try.
  * **Touch: LATER** (the reader's choice, 2026-11-28). What is known: the
    original has no pointer - its mouse is buttons 12/13/14 (`Tir` /
    `Vue première personne`) and motion that aims (`docs/UI.md`), both read
    by `sdlfront.cpp`; under GLES SDL's own touch-to-mouse probably feeds
    them (not tried); under deko3d SDL has no focus window and sends
    nothing, so touch would be read from libnx (`hidGetTouchScreenStates`).
  * The posed bodies on the GPU and the depth tie (`bakeDepthTie`) were
    done before (D2 / the bodies entry above).
* **D4a - THE REMASTER'S FIRST PART** (2026-11-27, the reader's *"Fais D4"*):
  the pack (`takesPack`, the codecs BC and ASTC: Maxwell samples both; a
  block file's levels copied as they are, every one under trilinear - the
  sampler's mip filter, `kSampTrilinear`), the per-pixel and the emitters'
  lights (`drawsPixelLights`, `drawsEmitterLights`, 64 in the frame's light
  block - the tiled points wait for D4d), the mist, the wet floors and the
  3D rain (`setWater`: the shader's, from the draws' bits and the frame's
  block), the body light (the pose block carries its tint), and
  `retexture` - the mode switch drops every texture and the pool comes again,
  from the pack or as shipped. The street: 31 of 35 textures from the pack's
  block files, uploaded in 7.8 ms; original work 8.5 ms (GPU 6.9),
  **remaster 15.1 ms (66 fps), GPU 14.7** - at the native 720p (no upscale
  yet), and with no bloom, grade, occlusion or reflection. The reader, after
  switching modes back and forth: *"pas de problèmes pour l'instant"*.
* **D4b - THE UPSCALE** (2026-11-27): the scene drawn `rs()` smaller in
  `colour_`'s top-left, brought to the output's size by EASU into `easu_`,
  sharpened by RCAS in the present pass, then dithered; the upscaled readback
  through both, raw; and `remasterConfigure` called before `init` (it never
  was: no upscale, no bloom could reach deko3d).
  * **THE CYAN PICTURE** (the reader's photo of the remaster session): AMD's
    EASU reads through `textureGather`, and on deko3d / Maxwell the gather
    returns the wrong components - `uam`'s TGSI asks components 0, 1, 2
    correctly, the picture comes out cyan anyway. Two frames captured on the
    console (`--frames 300 --dump`, the readback through EASU, fetched with
    the launcher's `--b64`): gathered, the reader's cyan; the same four
    texels FETCHED (`easu.frag` -DOMK_NO_GATHER), the street as it is.
  * **ITS COST** (Anekbah, the ladder with a rung after EASU): AMD's header
    through `uam`, fetched or gathered, and GLES's float transcription
    (`backends/deko3d/shaders/easu_lite.frag`, and RCAS under
    `present.frag` OMK_RCAS_LITE - the default here, `OMK_DEKO_FSR_AMD=1`
    for AMD's) cost the same: the upscaled present **9.9 ms, EASU 6.36 of
    it**, RCAS's present 3.58, against the native present's 2.73. Not the
    reads either (the scene target without `Usage2DEngine`: no change). On
    this GPU at the handheld clock EASU over 1280x720 costs about twice the
    original's whole native scene, so the frame is SLOWER upscaled: original
    13.1 ms (GPU 12.8) against 8.5 native, remaster 16.6 against 15.1. It
    pays only where the scene at the output's size costs more than ~10 ms
    over the drawn one's - the remaster's full-screen passes (D4c-e) may
    bring it there. GLES's whole frame with the same upscale is 8.5 ms: its
    compiler (Mesa's GLSL -> NIR) makes better code of the same arithmetic
    than `uam`'s TGSI path - not measured, inferred.
  * **NATIVE UNDER THE PRESET** (the reader's choice, 2026-11-27): deko3d
    does not take the preset's 1.5 (`kPresetUpscale`, GLES's on the Switch),
    a value set by hand still is (`--upscale`, `[Remaster] upscale`, OMK's
    menu) - `playgpu_deko.cpp`, said in the log. The street: original 8.1
    ms (124 fps), remaster 15.0. To be weighed again once D4c-e's
    full-screen passes raise the scene's cost.
* **D4c - the bloom and the grade (2026-11-27, on the console).** Vulkan's
  `recordPost` (`post.frag` itself, untranslated beyond `dkshaders.py`):
  with a glow or a grade the scene draws into `postSrc_` (RGBA8, the alpha
  the texel's light under the bloom), the glow's extraction and two blurs
  at a quarter of the size (320x180, RGBA16F), the halos in the rain at that
  size, then the final pass - the scene, the glow screened over it, the
  grade's LUT - into `colour_`, which the present pass reads as before. The
  pack's LIGHT MAPS (`_e`, BC4 blocks or R8 bytes) go up with their texture
  and are bound per draw at binding 1; the glow only when a draw bound one
  (Vulkan's `lightMapNow_`). No ambient occlusion: GLES's Switch draws none.
  * The street, `--bench` (bloom 1.6, the ANEKBAH grade): original 8.5 ms,
    unchanged (no post-pass without a glow or a grade); remaster 18.5 ms
    (54 fps), GPU 18.2, against 15.0 before - the glow and the grade 3.5
    ms. The ladder's scene rung (the post-pass recorded inside it): 14.45
    ms. A captured frame (`--frames --dump`, fetched with `--b64`): the
    lamps' and the fire's glow, the grade's colour - the picture right.
  * Not yet: the remaster's log lines still say "drawn by Vulkan and GLES
    only" (`texpack.cpp`, `playremaster_setup.cpp`) - true of the desktop
    builds, to be widened when D5 makes deko3d the Switch's default.
* **D4d - the anisotropy and the mapped shadow (2026-11-27, on the
  console).** RE-SCOPED from "the tiled lights and the relief": GLES's
  Switch draws neither, and the card's pack carries no normal maps (the
  relief's) - so D4d took what GLES draws there and deko3d did not
  (`kTakesAnisotropy`, `kTakesShadowMap`); the tiled lights and the relief
  stay beyond GLES, after D4e.
  * THE ANISOTROPY: the trilinear sampler's `maxAnisotropy` (GLES's and
    Vulkan's rule: only behind trilinear), set before `init`, moved by
    `retexture` with no frame in flight. The preset's 16x on the street:
    GPU 19.5 ms against D4c's 18.2 - about 1.3 ms.
  * THE MAPPED SHADOW: Vulkan's `shadowPass` (`shadow.vert`, a 1024x1024
    ZF32 map, 3x3 PCF in `scene.frag`); the frame's list opened by the pass,
    a barrier before it (the frame before still sampling the map) and after;
    the original's module off on a frame with a live map (it has no
    `litness`). Two departures from Vulkan, both measured:
    * THE CASTERS posed here, POSITIONS ALONE, into one buffer drawn once.
      Vulkan's `cpuPose` (first used) poses AND LIGHTS every corner of the
      draw's whole geometry and uploads it whole, once a caster: the street
      went to 62 ms (original) and 195 ms (remaster) of CPU a frame.
    * NO Y NEGATION: drawn with the scene's negated second row, the street
      gained a long false streak of shadow (2441 px darker than the fitted
      frame), Vulkan's same frame on the M1 none (mapped against fitted, 2
      px); drawn with Vulkan's matrix as it is, 385 px - the anisotropy's
      and the walkers' noise. So `OriginUpperLeft` maps Y into this target
      as Vulkan does. OPEN: why the scene's projection then needs its
      negation (`pushView`) and lands upright - the present chain is not yet
      read for the step that compensates. `OMK_DEKO_SHADOW_FLIP=1`, the A/B.
  * The street, `--shadow-quality mapped`: original 19.2 ms (GPU 19.0),
    remaster 29.2 (GPU 27.2), remaster with the shadows fitted 19.8 -
    GLES's sweep paid ~11 ms for the map (53.5 against 42.7). The most of
    it is the FRONTEND's, every backend's: with a map no body is culled by
    the view's sides (`sideCullBodies`, `cornersUnread` - an off-screen
    caster's shadow can fall in view), 155-213 bodies posed a frame against
    14-23, for 9 in the slab. A cull to the slab (bodies near its centre
    kept) would serve every backend - not done here. The Switch's preset
    keeps the shadows fitted.
* **D4e - the water and the floors' reflections (2026-11-27, on the
  console).** Vulkan's `drawWaterScene`: the draws above the plane through
  the reflected camera into `refl_` (the render size; RGBA8), the frame's
  depth serving both passes; then the frame, the water's draws (mode 1)
  and the reflecting floors' runs (mode 3, `Draw::reflect`) adding it at
  `gl_FragCoord` - the reflected camera goes through `pushView` as the
  frame's does, so no axis needs turning. The floors' reflection at half
  size in the image's top-left quarter. `begin` may now run twice in one
  frame (`inFrame_`): the second keeps the list, the pose buffer and the
  counts - a reset there would have let the frame's bodies overwrite the
  reflection's poses before the GPU read them.
  * Anekbah's street has neither (no "reflection's target" line): the
    places are JAUNPUR'S CANAL (area 1, `10524,-40,10284,180`, the water)
    and QALISAR'S NEON STREET (area 101, `15300,0,-10050,270` - the card's
    `floors.txt` lists Qalisar's three floors alone).
  * The canal: original 9.6 ms; remaster 34.9 (29 fps), water off 24.2 -
    the water's whole-size reflection 10.7 ms. Qalisar: original 8.4;
    remaster 25.0 (40 fps), floors off 19.6 - the floors' half-size one
    5.4 ms. Two frames captured on the console: the canal's railing and
    wall mirrored in the water, Qalisar's walkers and green sign in the
    floor, each the right way up.
  * THE SECOND REFLECTING LEVEL (`drawTwoReflections`, `[Remaster]
    reflections = 2`, the card's preset): Vulkan's - a second reflected pass
    into the image's top-right quarter (its clear scissored to it, the
    first's kept), a level-2 floor's run bit 22.
  * ITS OCCLUSION TEST (`secondLevelSeen`, Vulkan's and GLES's probe): in
    a floors' frame the second level's runs drawn again after the scene,
    depth LEQUAL, neither depth nor colour written, the samples counted
    (`DkCounter_SamplesPassed` reset, then reported into the slot's stamps
    report 14) and read when the slot comes round - two frames late with
    two in flight, Vulkan's one. On the console: the LAMP STREET draws the
    second pass once (frame 2, the level's fade still 0) and never again -
    Vulkan never; the RAISED WALK draws it from frame 2 to the end, one
    frame off at 3 while the camera settles - Vulkan from frame 3.
    * Qalisar's raised walk (`15000,-140,-10500,270`): remaster 28.0 ms
      (36 fps) with both levels, floors off 19.4 - the two 8.6 ms.
    * The proof is `engine: floor levels`' own: on the LAMP STREET
      (`10341,-260,-9507,90`) `OMK_SWAP_LEVELS=1 --reflections 2` (the
      street reflected through the SECOND pass and quarter) against
      `--reflections 1`: 0 pixels differ on the console, 0 bytes on
      Vulkan (M1) - a frame whose reflection moves 42768 pixels on Vulkan
      (`--reflections 0` against 1). On the raised walk, `--reflections 2`
      against 1 moves 1 pixel on the console and 1 on Vulkan with the
      card's `floors.txt` (the check's own list moves >1000) - no proof
      there either way.
    * deko3d against Vulkan at the lamp street, one level: 14419 pixels
      past 48 levels - not chased (the runs' anisotropy and packs differ:
      the card's against the M1's `~/omk-pack`).
* **D4 - the remaster**: the per-pixel and tiled lights, the shadow map, the
  pack (ASTC natively - Maxwell samples it), water and the two reflections,
  bloom and grade, the 3D rain and its veils, the dust once a pixel (the pass
  Vulkan deferred). Each measured against GLES on the console with `--bench`.
* **D5 - SUSPENDED BY THE READER, 2026-11-29** (*"je n'ai pas de mesure
  précise pour l'instant ... considère ce sujet comme clos/en suspens"*):
  GLES's GPU clock on the Switch does not measure what deko3d's does
  (below, "what GLES's clock measures"), so the gate as written cannot be
  read. GLES stays the default; the reader will try both builds and say.
  The backends are to stay choosable in the options:
  * **ONE NRO, BOTH BACKENDS, 2026-11-29** (the reader's choice, over
    relaunching the other NRO). `make switch` now links GLES and deko3d
    (`OMK_GPU_DUAL`, CMake's default; `make switch-deko` stays deko3d
    alone): `playgpu_gles.cpp`'s and `playgpu_deko.cpp`'s bodies are built
    under `...Gles` / `...Deko` (their `OMK_GPU_FN`, the plain names
    everywhere else), and `playgpu_switch.cpp` gives the plain names,
    choosing by `gpuDeko` - set when the window opens from
    `OMK_RENDERER=gles|deko3d`, else `[OMK] renderer`, else GLES. Fixed for
    the run: each backend takes libnx's one window its own way (an EGL
    surface through SDL, or deko3d's swapchain). Options row 8 lists
    "OpenGL - <name>" and "deko3d - <device>" (the one not running by its
    bare name), then the game's "Rendu logiciel"; choosing a GPU entry
    writes `[OMK] renderer`, taken at the next start. The romfs carries
    the deko3d modules; the NRO is 13.4 MB (GLES alone 11.3, deko3d alone
    13.2). On the console (a private `--config` and `--saves`): the first
    start chose GLES ("the default"), row 8 read `OpenGL - gles2`, moved
    to deko3d and saved - "written to .../dual-omk.ini; taken at the next
    start"; the second start chose deko3d ("[OMK] renderer") and row 8
    read `deko3d - Tegra X1 (deko3d)`.
* **THE TILED LIGHTS, 2026-11-29 - BUILT, MEASURED, TOO DEAR AS THEY
  STAND.** Why: the reader's "neon reflections faint or missing against
  Vulkan" - the pink pool under Qalisar's "?" sign is the curated surfaces'
  POINT lights, which reach the set only under per-pixel lighting, and the
  Switch's tier caps `all` at per-vertex (GLES froze there with 60 lights a
  pixel; `switch-port.md` §4). `dkrender.cpp` now loads `scene_tiled` /
  `scene_tiled_cut` (in the romfs since D0, never loaded), says
  `tilesLights()` under `setEmitterLights`, and in `begin` bins
  `View::points` (`omk::binLights`, Vulkan's) for the pass's camera - the
  frame's into region 0, the water / floor reflection's (and the second
  level's, its x origin in word 3) into region 1 - storage buffers 9 and 10,
  per slot, in a heap of their own (`tileHeap_`, ~4.2 MB a slot, made at the
  first frame that tiles); a LIT draw on such a pass takes the tiled module,
  the others keep their variant; texture 3 the flat normal map. Instrument:
  `OMK_TILE_CAP=N` (`lighttiles.cpp`, 0..64 lights a cluster).
  * Qalisar's neon stand (`save-appart`, night, 1280x720, handheld, the
    card's remaster preset, `--lighting perpixel` unless said), the plan
    run by itself (`bench/plan.txt`, `!` lines), GPU ms a frame:

    | run | GPU |
    |---|---|
    | tiles, every light (185 lights, 50877 listed - the Mac's count exactly) | 76-77 |
    | ... `--relief 0` | 77 (the frame identical: 0 pixels) |
    | tiles, lists EMPTY (`OMK_TILE_CAP=0`) - the module alone | 30 |
    | tiles, 4 a cluster (`OMK_TILE_CAP=4`, 34842 listed) | 41-42 |
    | no tiles, the 60 nearest a pixel (`OMK_NO_TILES=1`) | 116-119 |
    | per-vertex (today's tier) | 14.7 |

  * The picture: the pool is there - the floor and the pillar magenta, as
    the Mac's Vulkan draws it; 4 a cluster looks the same at a glance (87640
    pixels of 921600 apart by more than 24 levels: the falloff's edges).
    The 60-nearest way is what froze GLES: 117 ms here.
  * So the cost is in two parts: the full module (+15 ms over per-vertex
    with no light listed - every block in, where the variants leave them
    out) and the lights' loop (+11 ms at 4, +47 at 64). Open, in order:
    TILED VARIANTS (the LIGHTS-bit masks compiled with OMK_TILED), a Switch
    cap of ~4, the loop in fp16 (Maxwell's double rate); then whether `all`
    may raise the lighting to per-pixel under deko3d.
  * **THE TILED VARIANTS, 2026-11-29 - DONE.** The Switch's CMake compiles
    `scene_t<mask>` (and `_cut`) for each of the 31 masks with the LIGHTS
    bit, OMK_TILED with the mask's OMK_NO_<X>; `dkrender.cpp` loads them
    (`shTVar_`, "the full one and 31 of its 31 variants" on the console - a
    variant that does not load takes the full one's place) and a lit draw on
    a tiled pass takes `shTVar_[var | kVarLights]`. NRO 13.4 -> 14.9 MB. The
    same stand, GPU ms: every light 77 -> **69**, 4 a cluster 41.5 ->
    **35.5**, the lists empty 30 -> **24.7** - and the three frames
    BYTE-IDENTICAL to the full module's (0 pixels of 921600 each).
    What is left over per-vertex's 14.7 with no light listed (~10 ms) is
    per-pixel lighting itself: under it the set's opaque draws are lit
    (mode 3) and leave the original's module. NOTE: these runs are NATIVE
    1280x720 - deko3d does not take the preset's 1.5 upscale (D4b: EASU
    cost more than it saved without per-pixel lighting); with it the lights
    would be paid on 2.25x fewer pixels. Next: measure `--upscale 1.5` at 4
    a cluster and with every light.
  * **...AND UPSCALED, 2026-11-29** (`--upscale 1.5`: 853x480 rendered,
    27x15 tiles, EASU to 1280x720), GPU ms: 4 a cluster **28.7** (native
    35.5, 16058 listed), every light **46.8** (native 69), per-vertex 20.3
    (native 14.7 - D4b's finding holds without the lights). The picture at
    4 a cluster upscaled: the same pool, the floor and the pillar magenta.
    So per-pixel with the tiles at 4 a cluster, upscaled, fits a 30 fps
    frame's GPU in handheld (28.7 of 33.3) at +14 ms over today's tier;
    docked (768 MHz against 307) should have room. Open, the reader's to
    choose: whether the Switch's `all` takes per-pixel under deko3d (cap 4,
    the upscale with it), and fp16 for the loop.
  * **THE SWITCH'S TIER UNDER DEKO3D, 2026-11-29** (the reader's "on peut
    partir là-dessus"): `all` raises the lighting by the run's renderer -
    `allLighting(settings)`, `kAllLightingDeko` 1 (per pixel) where
    `dekoChosen` (`OMK_RENDERER`, else `[OMK] renderer` - read now BEFORE
    `all` is applied in `settings.cpp`), `kAllLighting` 0 under GLES as
    before; `kTileCapPlatform` 4 on the Switch (`lighttiles.h`); and
    `playgpu_deko.cpp` takes the preset's upscale again when the lighting is
    per pixel (it left it out for D4b's reason). On the console with
    `--enhance-all` alone: deko3d per pixel, 34842 listed (4 a cluster);
    GLES per vertex. **The reader's `omk.ini` holds `upscale = 1` and
    `framerate = 60`** - a key beats the preset, so the upscale stays off
    there until the reader changes them (the tier's numbers are at 30 fps).
  * **THE DYNAMIC UPSCALE, 2026-11-29** (`Renderer::setUpscaleDynamic`,
    deko3d only): the factor set becomes the MOST a frame is brought up;
    `dynamicStep`, at a frame's first `begin`, smooths the GPU's time
    (`readStamps`, a frame or two old) and moves the frame's factor
    (`up_`, `upMax_` the most) by 0.05 while it leaves [0.85, 1] x the
    target, then holds 15 frames; below x1.10 there is native alone (EASU
    off - native can be CHEAPER: Anekbah 29 ms native against 34.7 at
    x1.10), and a native frame over the target returns to x1.10 and keeps
    off native 300 frames. The targets are made native and the frame drawn
    in their top-left `rs()` (EASU's input viewport, as FSR 1 was made for);
    the reflection image too, so `scene.frag` places its quarters by the
    DRAWN size, `lg.streakN.zw` (0 on Vulkan: the image's own, as before).
    Target `kDynUpscaleBudget` 0.85 of the frame's period (28.3 ms at 30);
    first behind `[Remaster] dynamicupscale` / `--dynamic-upscale` (`e66ec92`;
    REPLACED below: every upscale on deko3d is dynamic);
    `OMK_DYN_TARGET=MS` an instrument. A log line every 120 frames, event
    `deko.upscale`. On the console (`--enhance-all --upscale 1.5`):
    * Qalisar's neon stand, dynamic: held x1.5 (28.6-29.7 ms over 28.3 -
      already the most); the frame BYTE-IDENTICAL to the fixed x1.5 one
      (0 pixels), the native-size reflection read through its drawn size;
      its GPU the same (28.7).
    * Anekbah's street: 25.2 ms at x1.5, inside the band - held.
    * `OMK_DYN_TARGET=50` at Anekbah: x1.5 -> x1.10 in 8 steps (34.7 ms),
      then native (the 9th, 29 ms) once the last step was the native one;
      `=33` at Qalisar: x1.45, 30 ms, held. The pictures at x1.45 and x1.10:
      the pool, the reflections, sharper.
    * **EVERY UPSCALE DYNAMIC** (the reader, 2026-11-29: "active
      l'upscale dynamique dès que l'upscale est activé, peu importe par
      quel moyen"): the key and flag are gone; `playgpu_deko.cpp` makes any
      upscale above 1 dynamic, `OMK_UPSCALE_FIXED=1` the instrument that
      holds it. Since an upscale set by hand now reaches frames where it
      does not pay (per-vertex Qalisar: 20.3 ms at x1.5 against 14.7
      native, EASU's cost), the regulator was reworked on four console
      rounds: it STARTS NATIVE; native over the target JUMPS to the most
      (a step to x1.10 saves ~17% of the pixels, about EASU's cost - it
      read as "no gain" and sent Qalisar back); every change restarts the
      mean after 3 skipped frames (the time read is 1-2 frames old); and
      the GUARD - an upscaled frame no cheaper than native's reference -
      goes native to CHECK it (the reference could be the arrival's light
      frames: Qalisar sent back for 300 frames twice), back to the most at
      once if native is slower, else native held 300 frames, doubled at
      each failed try up to 9000. On the console with the reader's
      `omk.ini` (upscale 1.5, 60 fps): per-vertex Qalisar tries x1.5 once
      (20.5 ms) and holds native (14.9); per-pixel Qalisar x1.5 within 120
      frames (28.8-29.7 ms); at 30 fps x1.5 with one ~18-frame check;
      Anekbah x1.5 inside the band (25 ms).
    * Open: docked (768 MHz) not measured; the factor's change shows as a
      step in sharpness, not judged in play yet.
* **THE REMASTER'S MISSING THREE, 2026-11-29** (the reader: "porte les
  trois dans cet ordre" - the renderer overrides Vulkan has and deko3d does
  not: the preload's, the ambient occlusion, the relief; MSAA and the
  supersample are enhancements, left).
  * **1. THE PRELOAD - DONE.** `setPreloadTextures` / `preloadStep` /
    `keepsPreload`, GLES's way: a prepared set's textures pinned where they
    are on the device (`Uploaded::pinned`, the pool's eviction spares
    them), the rest queued and uploaded a few a frame; one texture's upload
    (`uploadOne`) shared with the pool. On the console, the walk of
    `engine: preload` (Anekbah's street into ARESTO, `--stand
    6411,0,450,90 --hold 0*120,k200*160`): ARESTO's 7 uploaded ahead (3, 3,
    1), "taken - prepared ahead", and on arrival no "7 new" (the run
    without the preload uploads them there). The first cut's steps cost
    **~20 ms** of the frame each: `flushUploads` waited for the QUEUE, i.e.
    for the frame in flight. Now a preload's uploads go behind a fence
    (`flushUploads(false)`), their staging reused once it is passed
    (`upSettle`, at the next `stage`) - **0.6 ms** a step; the pool's loads
    still wait, as before.
  * **2. THE AMBIENT OCCLUSION - DONE.** Vulkan's `ao.frag`, its four modes
    (the half-size view z, the occlusion, the blurs x and y) recorded in the
    post-pass before its final (`recordAo`), which multiplies it in (`post`'s
    `ao`, texture 3); the depth made WITHOUT `HwCompression` when the AO is
    asked before `init` (a compressed depth is not sampled) and read through
    its own descriptor (`kImgDepth`); the images the NATIVE size's half,
    drawn in `rs()`'s half (the dynamic upscale). On the console (upscale
    held x1.5, `OMK_UPSCALE_FIXED`): **+~3 ms of GPU** (Anekbah 25.3 ->
    28.3, Qalisar 28.8 -> 32.1); the darkening at contacts - walls' feet,
    the pillar's base. Two faults on the way: (a) the CHARACTERS darkened -
    the frontend marked a body `castsShadow` (the shaders' BODY: alpha 0, no
    glow, no AO) only under MAPPED shadows, and the Switch's are fitted: a
    shared bug, every body marked now (`playframe_world_draw.cpp`
    `bodyMark`; the map's pass still runs only under `view.shadow.on`); (b)
    a band along the bottom and right edges - past the drawn part the
    occlusion read a stale view z: the z pass covers the whole image now,
    the clear's depth there the sky. 112k darkened pixels -> 39k.
  * **3. THE RELIEF - DONE.** `drawsRelief()` true; each texture's NORMAL
    MAP (`uploadNormalMap`: the pack's `_n` BC7 blocks, or the decoded
    RGBA8) uploaded with it, freed with it, bound a draw at texture 3 (the
    flat one, alpha 0, where it has none) - the tiled module's `relief()`.
    The Switch's pack had none (`switchpack` left them out: GLES draws no
    relief): `texpack_tool switchpack <pack> <out> 512 256 256` - the new
    fifth argument the normal maps' cap - adds the 1259 at 256x256 (BC7,
    the same blocks, levels above the cap dropped); the archive 426.6 ->
    537.6 MB, put on the card (`remaster/pack/pack.omkp`, 116 s at 4.7
    MB/s). On the console (upscale held x1.5, `--relief 0` beside the
    preset's 2): **+0.3-0.7 ms of GPU** (Anekbah 27.7 -> 28.3, Qalisar 31.6
    -> 31.9); 72k pixels at Qalisar move (the floor's grain under the
    neon's light), 7.6k at Anekbah. The relief rides the tiled module, so
    only under per-pixel lighting (`v.relief` is the preset's only when
    tiled).
* **D5 - the default**: when deko3d is ahead of GLES on every bench row and
  equal in the picture, `make switch` builds it and GLES stays a flag.
  * **THE GATE MEASURED, 2026-11-28 - NOT MET.** The first side-by-side
    run of the two NROs of `c9ec9f2` on the console (handheld, the card's
    `omk.ini` for both: upscale 1.00, anisotropy 16, trilinear, bloom 1.6,
    water 0.6, floors 1, reflections 2), `--bench ...:90:240`,
    `OMK_BENCH_STEPS=original|remaster`; work median / GPU ms:

    | place | GLES original | deko3d original | GLES remaster | deko3d remaster |
    |---|---|---|---|---|
    | Anekbah street | 11.3 / 5.4 | 8.4 / 7.5 | 16.6 / 9.1 | 18.7 / 18.4 |
    | Jaunpur canal | 16.6 / 8.4 | 9.5 / 9.4 | 33.3 / 17.1 | 34.8 / 35.0 |
    | Qalisar neon street | 16.6 / 7.1 | 8.4 / 8.3 | 16.7 / 13.7 | 25.1 / 24.7 |
    | Qalisar raised walkway | 10.7 / 5.4 | 8.7 / 8.5 | 16.7 / 13.3 | 28.2 / 27.9 |

    GLES's work sits on 16.6 / 33.3 although its log says "v-sync off"
    (Mesa's swap still waits on the refresh, it seems) - its GPU column
    is the comparison, and it agrees with the work: a 9 ms GPU frame
    lands on 16.6, a 17 ms one on 33.3. deko3d's GPU time is HIGHER on
    every row: by 1-3 ms in the original, about TWICE in the remaster.
    The pictures (`OMK_BENCH_SHOTS`, step 2 at Qalisar) are the same
    frame but for the walkers. So the earlier "GLES 53.5 ms" (D4d) was
    an old sweep's figure under other settings (mapped shadows, the
    preset's x1.5), not this GLES - deko3d had never been put beside the
    GLES of today. **D5 waits**: the default stays GLES until deko3d's
    remaster is found out (the suspicion from D4b: `uam`'s TGSI code for
    the same GLSL against Mesa's NIR - its ladder, rung by rung, against
    GLES's own timer per pass, is the next measurement).
  * **WHERE deko3d's REMASTER TIME GOES, 2026-11-28 - THE SCENE'S
    FRAGMENT SHADER.** The same two NROs, the same ini, the per-effect
    steps (`OMK_BENCH_STEPS=original|remaster|remaster, <key> off|...|
    remaster, every effect off (the pack alone)|anisotropy off|bilinear,
    not trilinear`), deko3d with `OMK_DEKO_LADDER=1` and two new rungs
    (8: the reflection's end, 9: the post-pass's start - the ladder's line
    now ends "the scene: reflection X (n of N frames), the frame's draws
    Y, post-pass Z"). GPU ms, GLES -> deko3d:

    | place | original | remaster | the pack alone (every effect off) |
    |---|---|---|---|
    | Anekbah street | 5.4 -> 7.2 | 9.1 -> 18.4 | 8.3 -> 17.6 |
    | Jaunpur canal | 8.4 -> 9.4 | 17.1 -> 35.0 | 10.7 -> 22.4 |
    | Qalisar raised walkway | 5.4 -> 8.5 | 13.3 -> 27.9 | 7.8 -> 17.8 |

    * NOT the effects: with every one off deko3d is still ~2.3x GLES, and
      each effect costs about twice its GLES price (the canal's water
      4.7 -> 10.9 ms, the walkway's floors 4.2 -> 8.9).
    * NOT the textures: both read the pack's same BC7/BC4 files (GLES:
      "1255 colours read as blocks"); on deko3d anisotropy off and
      bilinear change nothing (27.9 -> 28.4 / 28.9), where GLES's bilinear
      costs it 1.7 ms - deko3d is not sampling-bound.
    * NOT MSAA: GLES refuses it on the Switch ("8x MSAA refused"), and
      deko3d has none yet (`gpuRetarget` is a stub).
    * NOT the per-run push constants: `OMK_DEKO_PROBE=4` (one push a
      draw) leaves the walkway's remaster at 27.8.
    * **IT IS the fragment shader**: `OMK_DEKO_PROBE=1` (`fsq.frag` for
      every scene draw) takes the walkway's remaster from 27.9 to 10.9 ms
      - the frame's draws 13.5 -> 1.8, the reflection 7.8 -> 2.2 - and
      the original from 8.5 to 4.4. The module is Vulkan's whole
      `scene.frag`: **49 registers and 25.9 KB of code**
      (`scene.frag.dksh`'s program header: `num_gprs` 0x31, code 0x6500),
      against `scene_orig`'s 9 registers and 1.5 KB. `frameOrig_` needs no
      mapped shadow and no mist, so in the remaster (shadows 1, the
      preset's mist 0.5) nearly every draw runs the whole module - its
      per-pixel loop over up to 64 lights (`litColour`), the 3x3 PCF,
      wet, ripples, streaks, veil, dust - where GLES lights per VERTEX
      (8 lights at most, `kVertexLights`) and links lighter programs per
      feature (`remasterSources`).
    * Also found: the present pass is 2.7-2.9 ms a frame on deko3d (the
      565 dither in integers, `present.frag`), where GLES's is 0.0.
    * **The remedy, next:** variants of `scene.frag` for deko3d, picked
      per draw from what the draw and the frame ask (the per-pixel lights
      only where the draw is lit per pixel, the PCF only with a mapped
      shadow, the wet/mist/veil blocks only when on) - Vulkan's modules
      untouched. Then the present pass.
  * **THE SCENE'S VARIANTS, 2026-11-28 - the remaster 30-40% faster.**
    `scene.frag` gained six opt-outs (OMK_NO_LIGHTS, _SHADOW, _WEATHER,
    _REFL, _MIST, _BLOOM; OMK_ORIGINAL is all six), each compiling out a
    block only where its own test would have made it a no-op; Vulkan's
    modules are byte-identical SPIR-V (glslc -O, no define / OMK_TILED /
    OMK_LATE_DEPTH / both / OMK_ORIGINAL against HEAD). The Switch build
    compiles the 62 mixes in between (`scene_v<N>` and their `_cut`
    twins, bit order `dkrender.cpp`'s kVar*: 1 lights, 2 shadow, 4
    weather, 8 reflection, 16 mist, 32 bloom; 0 is `scene_orig`, 63
    `scene`), and `submit` picks one per draw from the frame (mapped
    shadow, mist, dust/veil) and the draw (`lit`, the water word's
    weather bits, water modes 1/3, `bloomMode`; a caster drops shadow).
    `OMK_DEKO_FULL=1` forces the whole module, for comparison. Registers
    / code: shadow+mist+bloom 20 / 4 KB, with per-pixel lights 30 / 9 KB,
    anything with weather 42-49, the whole one 49 / 26 KB.
    * **A CMake trap cost the first bench**: the row loop's
      `if(NOT on)` read `on` as the boolean constant ON (if() matches
      constants case-insensitively before variables), so no define was
      ever added and all 62 "variants" were the whole module (49
      registers each, the times unchanged). Check the `.dksh` headers
      (`num_gprs` at file offset 0x20) after any change to the rows.
    * GPU ms, the same three places and steps, deko3d before -> after
      (GLES):

      | place | original | remaster | the pack alone |
      |---|---|---|---|
      | Anekbah street | 7.2 -> 7.1 (5.4) | 18.4 -> 13.0 (9.1) | 17.6 -> 11.6 (8.3) |
      | Jaunpur canal | 9.4 -> 9.3 (8.4) | 35.0 -> 21.7 (17.1) | 22.4 -> 14.1 (10.7) |
      | Qalisar raised walkway | 8.5 -> 8.5 (5.4) | 27.9 -> 19.3 (13.3) | 17.8 -> 11.9 (7.8) |

      The walkway with `OMK_DEKO_FULL=1` in the same session: 13.5 /
      28.0 / 17.6. The ladder's frame's draws in the walkway's remaster
      13.6 -> 7.9 ms, its reflection 8.2 -> 5.0.
    * The picture: captures of the walkway, variants against the whole
      module, in two runs. The large differences are the moving things
      (walkers, the flying traffic, small props on the ground); the rest
      is 1-LSB speckle over the frame (step 1 77k pixels, the remaster
      141k, the pack alone 81k) and a 1-LSB dither-pattern on the canal's
      water in the remaster steps, which animates with the clock. Two
      runs are not the same frame, so this is NOT yet a proof of identity
      - a same-frame comparison (both modules on one frame) would be.
    * **Still above GLES everywhere** - the present pass's constant 2.7
      ms (GLES 0.0) is most of what is left in the original and a third
      of the gap in the remaster; it is next. D5's gate is not met.
  * **THE PRESENT PASS IN FLOATS, 2026-11-29 - 2.70 -> 1.14 ms.**
    `OMK_DEKO_PRESENT_PROBE` (1 `fsq.frag`, black and nothing read; 2 the
    dither off; 3 no draw; 4 the integer module; 9 cycles 0, 4, 2, 1 at
    240 presents each, so one run reads them side by side) on the walkway
    with the ladder, GPU ms of the "present draw" rung:

    | the present | integer `present.frag` | `present_float` |
    |---|---|---|
    | as played (dither on) | 2.70 | **1.14** |
    | the dither off | 1.81 | 0.75 |
    | `fsq.frag` (filling the image alone) | 0.22 | 0.22 |
    | no draw | 0.01 | - |

    So filling a 720p image costs 0.22 ms; the rest was the integer
    arithmetic - int<->float conversions and multiplies, slow on the
    Tegra's Maxwell - in 26 registers and 3.5 KB. `present.frag`'s
    OMK_PRESENT_FLOAT (`present_float.dksh`, 7 registers, 1 KB) is the
    frame's common case - no upscale, not `raw` - in single-precision
    floats, the same bytes: an exhaustive comparison against the integer
    path, every byte at every Bayer cell with the dither on and off,
    16384 cases, 0 differ (and 124 differ with trunc mutated to floor, so
    it can fail). The bench's shots go through `readback` (`raw`, the
    integer module), so they cannot compare this module on the console -
    the exhaustive table is the proof. Vulkan's SPIR-V is byte-identical
    (glslc -O, plain and OMK_RCAS_LITE, against HEAD). The upscale keeps
    `present_lite` / `present`, `raw` keeps `present`.
  * **THE GATE AGAIN, 2026-11-29 (`8939434`, the variants and the float
    present) - STILL NOT MET.** Both NROs built from that HEAD, the same
    four places, 13 steps (original, remaster, each of the ten strengths
    off, the pack alone), deko3d with the ladder. GPU ms, GLES / deko3d:

    | step | Anekbah | Jaunpur canal | Qalisar neon | Qalisar walkway |
    |---|---|---|---|---|
    | original | 5.4 / 5.6 | 8.4 / **7.5** | 7.1 / **6.3** | 5.4 / 6.5 |
    | remaster | 9.1 / 11.3 | 17.1 / 20.0 | 13.7 / 16.2 | 13.3 / 17.7 |
    | ... ao off | 9.1 / 11.2 | 17.2 / 19.9 | 14.2 / 16.3 | 13.7 / 17.8 |
    | ... bloom off | 9.2 / 11.2 | 17.4 / 20.0 | 14.1 / 16.8 | 13.8 / 18.6 |
    | ... bodylight off | 9.3 / 11.3 | 17.1 / 20.3 | 14.1 / 16.5 | 14.0 / 18.2 |
    | ... floors off | 9.2 / 11.4 | 17.4 / 20.1 | 11.0 / 12.4 | 9.3 / 12.0 |
    | ... fxlight off | 9.0 / 11.5 | 17.0 / 19.6 | 13.0 / 15.1 | 12.9 / 16.7 |
    | ... mist off | 8.2 / 10.1 | 16.0 / 18.3 | 13.3 / 15.5 | 13.4 / 17.6 |
    | ... rain3d off | 9.6 / 11.4 | 17.4 / 20.2 | 14.8 / 16.6 | 13.8 / 19.3 |
    | ... relief off | 9.2 / 11.2 | 17.1 / 20.3 | 14.4 / 16.5 | 14.6 / 18.9 |
    | ... water off | 9.1 / 11.2 | 12.3 / 14.3 | 14.3 / 16.6 | 14.3 / 18.3 |
    | ... wet off | 9.2 / 11.4 | 17.5 / 20.1 | 14.4 / 17.1 | 14.1 / 18.8 |
    | the pack alone | 8.4 / 10.2 | 10.8 / 12.5 | 9.3 / 10.8 | 7.9 / 10.6 |

    deko3d is ahead on GPU time in two rows (the original at the canal and
    at the neon street) and behind by 1.5-4.5 ms everywhere else - from
    ~2x in the remaster (2026-11-28) to 1.15-1.35x. The WORK median, the
    frame as played, is another story: GLES sits on the refresh (16.6 /
    33.3 ms) where deko3d does not, so the remaster plays at 11.6 / 20.2 /
    16.5 / 18.0 ms on deko3d against 16.6 / 33.3 / 16.7 / 16.7 on GLES -
    ahead but at the walkway. The gate as written is the GPU column. The
    pictures (`OMK_BENCH_SHOTS`, neon street, steps 1 and 2) are the same
    frame but for the walkers. Still in deko3d's frame: the post-pass
    (~2.9 ms in the remaster) and the reflection (5-6 ms at the walkway).
  * **THE POST-PASS AND THE REFLECTION TAKEN APART, 2026-11-29.**
    `OMK_DEKO_POST_PROBE` (1 no post-pass, its rungs kept; 2 no glow, the
    final pass alone; 3 the reflection's pass with no draws; 4 the final
    pass by the whole `post.frag`; 9 cycles 0..4 at 240 frames) on the
    walkway, two runs; GPU ms:

    | the walkway's remaster | post-pass | reflection |
    |---|---|---|
    | the final pass by the whole `post.frag` (before) | 2.92 | 5.2 |
    | ... by `post_comp` (now) | **2.49** | 5.2 |
    | no post-pass at all | 0.00 | 5.0 |
    | no glow, the final pass alone (`post_comp`) | 0.85 | 5.9 |
    | the reflection's pass with no draws | 2.6 | **0.09** |
    | (run 1) the final pass `fsq.frag`, black | 1.67 | 5.1 |
    | (run 1) `post_comp` with no grade | 2.20 | 5.5 |

    * The ladder adds nothing: no post-pass reads 0.00.
    * **The final pass**: `post.frag`'s OMK_POST_COMPOSITE
      (`post_comp.dksh`, 10 registers and 1 KB against 22 and 6.9 KB) is
      mode 2 alone, the same expressions, without the halo's arm - deko3d
      never hands mode 2 a halo, it draws the halos in their own pass
      (mode 3). 1.47 -> 1.04 ms; the grade's two LUT reads are ~0.3 of
      it. Now the default; Vulkan's SPIR-V is byte-identical.
    * **The glow chain is 1.64 ms** at 320x180: the extraction, the two
      21-tap blurs, the halos' 25 taps in the rain, a barrier between
      each. NOT the in-shader `exp` / `cos` / `sin`: `uam` unrolls and
      folds them - the blur with a constant weight table compiles to the
      same 1.8 KB / 22 registers as the loop (`build/dkstudy/post/`).
      GLES runs the same passes with the same shader text. A cheaper
      blur (bilinear pairs, 11 taps) would no longer be the same bytes.
    * **The reflection is its draws**: an empty reflection pass is 0.09
      ms, so its 5.2 ms are the ~400 draws through the reflected camera.
      Not their per-pixel lights (run 1: the reflection without the
      `kVarLights` bit, 5.4 ms - no change).
    * Open: in the gate run the ladder line printed last before the
      "bloom off" step's summary reads a post-pass of 2.93 ms, where no
      glow measures 0.85 - either that step does not reach deko3d's
      `bloom_`, or the ladder's 60-frame line is not the step's (the two
      clocks are not aligned). Not yet read.
  * **GLES PASS BY PASS, 2026-11-29 - `OMK_GLES_LADDER=1`.** GLES on the
    Switch gained deko3d's ladder: `glQueryCounterEXT` timestamps
    (`GL_TIMESTAMP_EXT`, EXT_disjoint_timer_query) at the frame's start
    (its shadow pass, else `begin`), `begin`, the reflection's end, the
    post-pass's start and end, and the frame's end before the swap; a
    ring of four frames, each read when answered, the means said every 60
    frames ("gles ladder (GPU ms, mean of N): shadow, reflection, the
    frame's draws, post-pass, present and the rest; total"). Its total
    agrees with GLES's own `gpuFrameMs` within 0.2 ms. Found reading it:
    GLES's `gpuFrameMs` opens at `begin`, AFTER `shadowPass` (`runPass`
    records the shadow first) - so GLES's GPU column never counted its
    shadow pass, where deko3d's does (inside its "state+blocks" rung,
    0.05-0.34 ms, so the bias is small). Both NROs of `051dada`, three
    steps, four places; GPU ms, GLES / deko3d (deko3d's draws + clears
    against GLES's draws, which include its clears):

    | place, step | reflection | the frame's draws | post-pass | present (+ the rest) | GPU |
    |---|---|---|---|---|---|
    | Anekbah, original | - | 5.26 / 4.21 | - | 0.31 / 1.14 | 5.4 / 5.6 |
    | Anekbah, remaster | - | 5.82 / 6.57 | 1.98 / 2.59 | 1.21 / 1.14 | 9.1 / 10.9 |
    | canal, original | - | 8.15 / 6.08 | - | 0.27 / 1.14 | 8.4 / 7.4 |
    | canal, remaster | 4.67 / 5.61 | 9.17 / 10.20 | 2.01 / 2.52 | 1.11 / 1.14 | 17.1 / 19.6 |
    | neon street, original | - | 6.74 / 4.95 | - | 0.24 / 1.14 | 7.1 / 6.3 |
    | neon street, remaster | 2.98 / 2.91 | 8.02 / 8.92 | 1.74 / 2.51 | 1.13 / 1.14 | 13.8 / 15.7 |
    | walkway, original | - | 5.36 / 5.17 | - | 0.16 / 1.14 | 5.4 / 6.5 |
    | walkway, remaster | 4.36 / 5.01 | 6.10 / 8.43 | 1.75 / 2.49 | 1.14 / 1.14 | 13.3 / 17.3 |

    * In the ORIGINAL deko3d's draws are the faster (by up to 2 ms); what
      it loses there is the present - GLES's ~0.25 ms against 1.14 - and
      0.3 ms of "state+blocks". GLES's present program (`kPresentFrag`)
      is the same arithmetic in floats with a Bayer TEXTURE; its "present
      and the rest" rises to ~1.1 in the remaster, so something else of
      the remaster's lands after its post-pass there - not yet read.
    * In the REMASTER deko3d loses in the frame's draws (0.7-2.3 ms, the
      walkway's floors most), the post-pass (0.5-0.75 ms: the same passes
      and shader text; GLES even copies the frame out first) and the
      reflection at the canal and the walkway (0.65-0.95 ms).
    * The scene's colour, the post-pass's source and the reflection were
      made WITHOUT hardware compression (`makeTargets`, `makeReflection`,
      `makePost`) - no fast clear (deko3d's clears 0.36-0.57 ms) and full
      traffic for every pass over them. Tried next:
  * **THE SCENE'S IMAGES COMPRESSED, 2026-11-29 - 0.3-0.5 ms every row.**
    `colour_`, `postSrc_` and `refl_` now carry `DkImageFlags_HwCompression`
    (`rtCompress()`; `OMK_DEKO_NO_COMPRESS=1` makes them as before). The
    same four places and three steps, deko3d GPU ms before -> after: the
    original 5.6 -> 5.2, 7.4 -> 7.1, 6.3 -> 5.9, 6.5 -> 6.2; the remaster
    10.9 -> 10.5, 19.6 -> 19.1, 15.7 -> 15.3, 17.3 -> 16.8; the pack alone
    9.5 -> 9.2, 12.1 -> 11.8, 10.2 -> 9.9, 9.9 -> 9.5 (Anekbah, the canal,
    the neon street, the walkway). Nearly all of it is the clears (0.36-
    0.57 -> 0.13-0.16 ms); the draws, the reflection and the post-pass
    hardly move. The readback (the copy engine's `CopyImageToBuffer` from
    a compressed `colour_`) reads it right: the neon street's shots are
    the same picture as before but for the walkers.
  * **THE PRESENT AGAIN, AND WHAT GLES'S CLOCK MEASURES, 2026-11-29.**
    * deko3d's present taken apart (`OMK_DEKO_PRESENT_PROBE` 5 and 6,
      `deko/present_diag.frag`, the walkway): the float module 1.14 ms;
      the texel copied out by `texelFetch`, nothing else, 0.28; by
      `texture()` at a normalised coordinate (GLES's way) 0.58; black,
      nothing read, 0.23. So reading and writing the picture is 0.05 ms
      and the module's ARITHMETIC 0.86. A module with no integer at all
      (the Bayer cell from `mod` and `abs`, `floor(x + 0.5)` for `round`;
      checked against `bayer4` over 64x64 cells) was SLOWER, 1.27 - the
      integers were not the cost; dropped.
    * GLES's "present 0.16-0.31 ms" in the original cannot be the same
      arithmetic on the same GPU - deko3d's bare copy alone costs 0.28. A
      `glFinish` before each of GLES's marks (`OMK_GLES_LADDER=2`) gives,
      at the walkway: present 1.26, post-pass 2.84, reflection 5.6-5.9,
      total 7.9 (original) and 17.6-18.0 (remaster) against the timer's
      5.4 and 13.3. **So Mesa's timer on the Switch (TIME_ELAPSED and the
      timestamps both) counts the GPU TAKING the commands, not finishing
      them: work still in flight at a mark is left out, most of all at the
      frame's end, where nothing makes the GPU wait.** But the `glFinish`
      figures over-count too: each leaves the GPU idle for the CPU's round
      trip - the "shadow" span, two marks with nothing between (fitted
      shadows here, no shadow pass), reads 0.93-1.5 ms of it.
    * deko3d's timestamps are not so: a full barrier before each of its
      marks (`OMK_DEKO_LADDER=2`) leaves the walkway at 6.2 / 16.9 ms,
      against 6.2 / 16.8 without - its ladder and its GPU column were
      already the work done.
    * **So the gate's GPU column is not like for like**: GLES's is low by
      what its clock misses, by an amount this cannot pin down (between 0
      and its `glFinish` excess). The frame AS PLAYED is: on 2026-11-29's
      gate run deko3d's work median beat GLES's in every original row
      (9.4 / 8.3 / 8.7 / 8.3 ms against 11.4 / 16.6 / 16.6 / 10.7), every
      pack-alone row, and three remaster rows of four (the walkway 18.0
      against 16.7, since then 17.2 with the compressed images).
  * A reader's report, 2026-11-29: "the options always show OpenGL as the
    graphics API, even on the deko3d build" (the sneak's options). Run on
    the console, the deko3d NRO's video page reads `[Accélération 3D|deko3d
    - Tegra X1 (deko3d)]` (start menu, `--keys 0,0xD0,0xD0,0x1C,0x1C`, a
    private `--saves`); the reader then said they had probably launched the
    GLES NRO. Both builds share one name in hbmenu ("OMK").

## Traps

* The image's `uam` is at `/opt/devkitpro/tools/bin/uam`; the colima VM
  mounts only the repo and `/Volumes/omk-devtools/switch` (a scratch folder
  elsewhere reads as "Could not open input file").
* `uam` has no include path and no `-D` - the translator does both.
