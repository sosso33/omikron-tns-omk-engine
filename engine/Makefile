# engine/ - the portable replica. C++20 (std::span), no dependencies.
#
# Sources are globbed by subsystem, so adding a file to src/<subsystem>/ needs
# no edit here; each tools/*.cpp builds into its own binary the same way.
# Includes are written from the src/ root - "formats/iam.h", "script/script.h" -
# which is what -Isrc is for, and what keeps them stable when a file moves.
#
# ---------------------------------------------------------------------------
# WHY THIS COMPILES TO OBJECTS RATHER THAN WHOLE PROGRAMS
#
# The first version of this file built each tool with one command:
#
#     build/%: tools/%.cpp $(SRC) $(HDRS) ;  $(CXX) -o $@ $< $(SRC)
#
# which is short, correct, and quadratic. Every one of the ~37 tools
# recompiled every one of the ~40 sources, so a build was ~1500 translation
# units; and because each binary depended on `$(HDRS)`, touching ANY header
# rebuilt all of them. Editing one line of one file cost a full rebuild -
# minutes - and `verify.py` runs `make -s` once per engine check, so the test
# suite paid it too. That is where an hour and a half of a session went.
#
# Now each source compiles once into build/obj/**.o and the tools link against
# them, so one edited file is one compile plus the links that need it.
# `-MMD -MP` writes a .d beside every object listing the headers it actually
# included, so a header edit rebuilds exactly what included it and nothing
# else - which is strictly better than the blanket $(HDRS) dependency, not
# just faster. -MP adds phony targets for those headers so a DELETED header
# does not wedge the build with "no rule to make target".
#
# The build is parallel by default because the objects are independent and the
# dependency graph is now complete enough to trust. Override with `make -j1`.
# ---------------------------------------------------------------------------
CXX      ?= c++
# `-Ithird_party` is the VENDORED header (pl_mpeg). A8 distinguishes it from a
# system dependency: it is checked in, so the default build may use it and
# `make` still needs nothing installed - a missing one is a broken checkout,
# not a disabled frontend.
CXXFLAGS ?= -std=c++20 -O2 -Wall -Wextra -Wpedantic -Wshadow -Isrc -Ithird_party
DEPFLAGS := -MMD -MP
# VR (`todo/quest-port.md` §5): `VR=1` (the default here) defines OMK_VR for
# every object of this Makefile - `src/vr/`, `backends/vr/`, and the few
# `#if OMK_VR` lines at the renderer and the frontend. The Vita, the classic
# Mac, the 3DS and the PowerPC builds have their own build files, never define
# it, and compile `src/vr/` empty and `backends/sdl/playvr_off.cpp`'s stubs.
# `override`, so `make release`'s CXXFLAGS on the command line keep it.
VR ?= 1
ifeq ($(VR),1)
override CXXFLAGS += -DOMK_VR=1
endif
# THE REMASTER (`todo/remaster.md`): `REMASTER=1` (the default here) defines
# OMK_REMASTER - the texture, interface, font and film packs, the block
# formats, the lighting, the upscale, the preload. Its code lives in its own
# files: the modules (`src/o3de/texpack.*` and the rest, compiled EMPTY
# without it), `backends/remaster/` (the frontend's half, this Makefile and
# Android's only) and `backends/gles/glesrender_remaster.cpp`; the shared
# files keep thin calls that `backends/sdl/playremaster_off.cpp` stubs. The
# Vita, the classic Mac, the 3DS and the PowerPC builds never define it.
# `make noremaster` builds the viewers without it (`verify.py: engine:
# remaster switch`).
REMASTER ?= 1
ifeq ($(REMASTER),1)
override CXXFLAGS += -DOMK_REMASTER=1
endif

SRC   := $(wildcard src/*/*.cpp)
# `run_vulkan.cpp` is EXCLUDED from the default set on purpose: it links the
# Vulkan backend, and `PORTING` A1/A8 rule 1 says `make` on a machine with
# nothing installed must build every tool and pass the suite. It is built by
# the `vulkan` target instead. Sweeping it in here broke exactly that property
# the first time, with an undefined-symbol link error on a clean build.
TOOLS := $(filter-out tools/run_vulkan.cpp tools/shadow_probe.cpp tools/perpixel_probe.cpp tools/present_probe.cpp tools/pad_probe.cpp,$(wildcard tools/*.cpp))
# ...and without the remaster, its own tools: they ARE its modules' drivers
REMASTER_TOOLS := tools/texpack_tool.cpp tools/tex_encode.cpp tools/font_hd.cpp tools/door_census.cpp \
                  tools/smooth_probe.cpp
ifneq ($(REMASTER),1)
TOOLS := $(filter-out $(REMASTER_TOOLS),$(TOOLS))
endif
BINS  := $(patsubst tools/%.cpp,build/%,$(TOOLS))

OBJDIR   ?= build/obj
# OMK_VR CHANGES STRUCT LAYOUTS (`RCamera`, `PlayState`), and make does not
# track flags: an object built with one value linked beside one built with the
# other is memory corruption, not a stale feature. So the object tree records
# the VR value it was built with, and a different one empties it first.
# (OMK_REMASTER too: it changes the same layouts' meaning - the stamp holds both)
ifneq ($(shell cat $(OBJDIR)/.vr 2>/dev/null),$(VR)$(REMASTER))
$(shell rm -rf $(OBJDIR) && mkdir -p $(OBJDIR) && echo $(VR)$(REMASTER) > $(OBJDIR)/.vr)
endif
# the viewer's binary - `make release` puts its own elsewhere
PLAY_BIN ?= build/omk-play
SRCOBJS  := $(patsubst %.cpp,$(OBJDIR)/%.o,$(SRC))
TOOLOBJS := $(patsubst %.cpp,$(OBJDIR)/%.o,$(TOOLS))
DEPS     := $(SRCOBJS:.o=.d) $(TOOLOBJS:.o=.d)

# Parallel unless the caller said otherwise. `nproc` on Linux, `sysctl` on
# macOS, and 4 if neither answers - a wrong guess costs speed, not
# correctness.
NPROC := $(shell nproc 2>/dev/null || sysctl -n hw.ncpu 2>/dev/null || echo 4)
MAKEFLAGS += -j$(NPROC)

# `omk-play` IS THE DEFAULT, because it is what this project is for: the
# playable replica, not the probes that measure it. It was a separate target
# until 2026-09-06, and the cost of that showed the same day - a change to the
# load panel was built with plain `make`, which left the viewer stale, and a
# reader met a menu that drew nothing.
#
# PORTING A8 rule 1 still holds - "`make` with nothing installed builds every
# tool and passes the suite" - because the `play` target below already prints
# why and exits 0 when SDL is absent rather than failing. So this adds a
# window where one can be built and a one-line note where one cannot.
all: $(BINS) play

# ---------------------------------------------------------------------------
# THE OPTIONAL LIVE FRONTEND
#
# `docs/PORTING.md` A8 rule 1: `make` with nothing installed builds every tool
# and passes the suite. So the window is a SEPARATE target, its sources live
# outside the `src/*/*.cpp` glob, and nothing above depends on it. `make play`
# on a machine without SDL prints why and exits 0 rather than failing a build
# that is supposed to be dependency-free.
#
# A8 names SDL3; SDL2 is what shipped on the machine this was written on, and
# the dozen calls the frontend uses exist in both, so 3 is preferred and 2 is
# accepted. Recorded in A8 rather than left to be discovered.
SDL_PKG   := $(shell pkg-config --exists sdl3 && echo sdl3 || (pkg-config --exists sdl2 && echo sdl2))
SDL_CFLAGS := $(if $(SDL_PKG),$(shell pkg-config --cflags $(SDL_PKG)))
SDL_LIBS   := $(if $(SDL_PKG),$(shell pkg-config --libs $(SDL_PKG)))
SDL_DEFS   := $(if $(filter sdl3,$(SDL_PKG)),-DOMK_SDL3)

# ---------------------------------------------------------------- VULKAN
#
# `PORTING` A1: a bare checkout with no Vulkan SDK must still `make` and pass
# the whole suite, so this is its own target and nothing under src/ or tools/
# refers to it. A8 lists "Vulkan loader + MoltenVK" as an OPTIONAL system
# dependency, the same status as SDL.
#
# The shaders are compiled to SPIR-V by `glslc` and embedded as C arrays, so
# the binary carries them and there is no runtime path to get wrong. The GLSL
# stays in the tree and readable; the .inc files are build output.
VK_PKG    := $(shell pkg-config --exists vulkan && echo vulkan)
# the Vulkan backend is desktop-only and carries the remaster through and
# through (its post passes, its pack uploads): a build without it has none
VK_CFLAGS := $(if $(VK_PKG),$(shell pkg-config --cflags vulkan))
VK_LIBS   := $(if $(VK_PKG),$(shell pkg-config --libs vulkan))
GLSLC     := $(shell command -v glslc 2>/dev/null)
# (both: the viewer takes Vulkan when EITHER is there - `$(VK_PKG)$(GLSLC)`)
ifneq ($(REMASTER),1)
VK_PKG :=
VK_CFLAGS :=
VK_LIBS :=
GLSLC :=
endif
VK_SHADERS := build/shaders/scene.vert.inc build/shaders/scene.frag.inc build/shaders/scene_tiled.frag.inc \
              build/shaders/scene_cut.frag.inc build/shaders/scene_tiled_cut.frag.inc \
              build/shaders/fsq.vert.inc build/shaders/fsq.frag.inc \
              build/shaders/shadow.vert.inc \
              build/shaders/present.frag.inc build/shaders/easu.frag.inc build/shaders/under.frag.inc \
              build/shaders/post.frag.inc \
              build/shaders/ao.frag.inc build/shaders/ao_ms.frag.inc

build/shaders/%.inc: backends/vulkan/shaders/%
	@mkdir -p build/shaders
	$(GLSLC) -mfmt=c -Ithird_party -o $@ $<

# the remaster's upscale (A6): AMD FSR 1, vendored, included by both
build/shaders/present.frag.inc build/shaders/easu.frag.inc: third_party/ffx_a.h third_party/ffx_fsr1.h

# the scene's fragment shader again, with the remaster's TILED point lights
# (`o3de/lighttiles.h`) - its own module, bound only when the tiles are on
build/shaders/scene_tiled.frag.inc: backends/vulkan/shaders/scene.frag
	@mkdir -p build/shaders
	$(GLSLC) -mfmt=c -DOMK_TILED -fshader-stage=frag -o $@ $<

# ...and both again with the CUTOUT's late depth (`scene.frag` OMK_LATE_DEPTH):
# the opaque cutout draws' pipelines alone
build/shaders/scene_cut.frag.inc: backends/vulkan/shaders/scene.frag
	@mkdir -p build/shaders
	$(GLSLC) -mfmt=c -DOMK_LATE_DEPTH -fshader-stage=frag -o $@ $<
build/shaders/scene_tiled_cut.frag.inc: backends/vulkan/shaders/scene.frag
	@mkdir -p build/shaders
	$(GLSLC) -mfmt=c -DOMK_TILED -DOMK_LATE_DEPTH -fshader-stage=frag -o $@ $<

# the ambient occlusion's again, for a MULTISAMPLED depth (`--aa`)
build/shaders/ao_ms.frag.inc: backends/vulkan/shaders/ao.frag
	@mkdir -p build/shaders
	$(GLSLC) -mfmt=c -DOMK_MS -fshader-stage=frag -o $@ $<

# Both optional targets depend on $(SRCOBJS) rather than assuming they are
# current. They compile their own source fresh and LINK the prebuilt objects,
# so a header change that alters a struct's layout - `Geometry` growing a field
# did exactly this - gives the two halves different ideas of that layout and
# links them anyway. The symptom was a feature silently not happening, with no
# error and no warning, and it cost a debugging round.
.PHONY: vulkan
vulkan: $(SRCOBJS)
ifeq ($(VK_PKG),)
	@echo "no Vulkan found (pkg-config vulkan) - the GPU renderer is optional;"
	@echo "everything else builds and the suite passes without it (PORTING A1/A8)."
else ifeq ($(GLSLC),)
	@echo "Vulkan found but glslc is not - install shaderc to compile the shaders."
else
	@$(MAKE) -s $(VK_SHADERS)
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $(VK_CFLAGS) -Ibuild/shaders -o build/run_vulkan \
	    tools/run_vulkan.cpp backends/vulkan/vkrender.cpp $(SRCOBJS) $(VK_LIBS)
	$(CXX) $(CXXFLAGS) $(VK_CFLAGS) -Ibuild/shaders -o build/shadow_probe \
	    tools/shadow_probe.cpp backends/vulkan/vkrender.cpp $(SRCOBJS) $(VK_LIBS)
	$(CXX) $(CXXFLAGS) $(VK_CFLAGS) -Ibuild/shaders -o build/perpixel_probe \
	    tools/perpixel_probe.cpp backends/vulkan/vkrender.cpp $(SRCOBJS) $(VK_LIBS)
	$(CXX) $(CXXFLAGS) $(VK_CFLAGS) -Ibuild/shaders -o build/present_probe \
	    tools/present_probe.cpp backends/vulkan/vkrender.cpp $(SRCOBJS) $(VK_LIBS)
	@echo "built build/run_vulkan and build/shadow_probe against $(VK_PKG)"
endif

# THE VIEWER IS BUILT FROM OBJECTS, like everything else (2026-09-29). `play`
# used to compile `play.cpp` (~21 000 lines) and its renderer straight into the
# binary on every invocation - a phony target with no object and no dependency
# file, so `make` had nothing to compare and paid ~50 s each time, and every
# `verify.py` check that renders ran `make -s play` first. Each variant now
# compiles into its OWN object directory (the variants compile `play.cpp` with
# different flags, so their objects must never mix), with `-MMD -MP` like the
# engine objects, and `build/omk-play` / `build/omk-play-gles` are real file
# targets. `play` and `play-gles` stay the entry points and print as before.
# ...and per SDL: the frontend's objects carry `-DOMK_SDL3` or not, and an
# SDL3 object linked into an SDL2 build imported calls that build never made
# (the remaster audit's trap, 2026-10-24) - SDL3's in their own directories
PLAY_SDL_SUFFIX := $(if $(filter sdl3,$(SDL_PKG)),-sdl3)
PLAY_SW_DIR := $(OBJDIR)/play-sw$(PLAY_SDL_SUFFIX)
PLAY_VK_DIR := $(OBJDIR)/play-vk$(PLAY_SDL_SUFFIX)
PLAY_GL_DIR := $(OBJDIR)/play-gles$(PLAY_SDL_SUFFIX)
PLAY_SW_FLAGS := $(SDL_CFLAGS) $(SDL_DEFS)
PLAY_VK_FLAGS := $(SDL_CFLAGS) $(SDL_DEFS) $(VK_CFLAGS) -DOMK_VULKAN -Ibuild/shaders
PLAY_GL_FLAGS := $(SDL_CFLAGS) $(SDL_DEFS) -DOMK_GLES
PLAY_DEPS := $(wildcard $(PLAY_SW_DIR)/*.d $(PLAY_VK_DIR)/*.d $(PLAY_GL_DIR)/*.d)

# Every `backends/sdl/*.cpp` - `play.cpp`, and since `todo/play-split.md` S1c
# `sdlfront.cpp` - compiles once per variant, into that variant's directory.
# ...except the INSTRUMENTS, which are one of two files (todo/play-split.md S6):
# `playharness.cpp`, the harnesses every check drives, or with `INSTRUMENTS=0`
# `playharness_off.cpp`, the same methods as empty stubs - a build without them.
INSTRUMENTS ?= 1
PLAY_SDL_SRCS := $(filter-out backends/sdl/playharness$(if $(filter 0,$(INSTRUMENTS)),,_off).cpp \
                 backends/sdl/playgpu_%.cpp,$(wildcard backends/sdl/*.cpp))
# A stamp per value, so switching INSTRUMENTS RELINKS: the swapped object is
# older than the binary, and make compares nothing else. The SDL package is
# in it for the same reason.
INSTR_STAMP := $(OBJDIR)/instruments-$(INSTRUMENTS)-$(SDL_PKG).stamp
$(INSTR_STAMP):
	@mkdir -p $(@D)
	@rm -f $(OBJDIR)/instruments-*.stamp
	@touch $@
# ...and THE GPU WINDOW, one file per variant (todo/play-split.md S5): the
# code that talks to a backend lives there, so the rest carries no #if for it
# ...and the VR half (`backends/vr/`), whose files compile empty without OMK_VR
PLAY_VR_SRCS := $(wildcard backends/vr/*.cpp)
# ...and the REMASTER's (`backends/remaster/`), empty without OMK_REMASTER
PLAY_RM_SRCS := $(wildcard backends/remaster/*.cpp)
PLAY_SW_OBJS := $(PLAY_SDL_SRCS:backends/sdl/%.cpp=$(PLAY_SW_DIR)/%.o) $(PLAY_SW_DIR)/playgpu_none.o \
                $(PLAY_VR_SRCS:backends/vr/%.cpp=$(PLAY_SW_DIR)/%.o) \
                $(PLAY_RM_SRCS:backends/remaster/%.cpp=$(PLAY_SW_DIR)/%.o)
PLAY_VK_OBJS := $(PLAY_SDL_SRCS:backends/sdl/%.cpp=$(PLAY_VK_DIR)/%.o) $(PLAY_VK_DIR)/playgpu_vulkan.o \
                $(PLAY_VR_SRCS:backends/vr/%.cpp=$(PLAY_VK_DIR)/%.o) \
                $(PLAY_RM_SRCS:backends/remaster/%.cpp=$(PLAY_VK_DIR)/%.o)
PLAY_GL_OBJS := $(PLAY_SDL_SRCS:backends/sdl/%.cpp=$(PLAY_GL_DIR)/%.o) $(PLAY_GL_DIR)/playgpu_gles.o \
                $(PLAY_VR_SRCS:backends/vr/%.cpp=$(PLAY_GL_DIR)/%.o) \
                $(PLAY_RM_SRCS:backends/remaster/%.cpp=$(PLAY_GL_DIR)/%.o)
$(PLAY_SW_DIR)/%.o: backends/remaster/%.cpp
	@mkdir -p $(@D)
	$(CXX) $(CXXFLAGS) $(DEPFLAGS) $(PLAY_SW_FLAGS) -c -o $@ $<
$(PLAY_VK_DIR)/%.o: backends/remaster/%.cpp | $(VK_SHADERS)
	@mkdir -p $(@D)
	$(CXX) $(CXXFLAGS) $(DEPFLAGS) $(PLAY_VK_FLAGS) -c -o $@ $<
$(PLAY_GL_DIR)/%.o: backends/remaster/%.cpp
	@mkdir -p $(@D)
	$(CXX) $(CXXFLAGS) $(DEPFLAGS) $(PLAY_GL_FLAGS) -c -o $@ $<
$(PLAY_SW_DIR)/%.o: backends/vr/%.cpp
	@mkdir -p $(@D)
	$(CXX) $(CXXFLAGS) $(DEPFLAGS) $(PLAY_SW_FLAGS) -c -o $@ $<
$(PLAY_VK_DIR)/%.o: backends/vr/%.cpp | $(VK_SHADERS)
	@mkdir -p $(@D)
	$(CXX) $(CXXFLAGS) $(DEPFLAGS) $(PLAY_VK_FLAGS) -c -o $@ $<
$(PLAY_GL_DIR)/%.o: backends/vr/%.cpp
	@mkdir -p $(@D)
	$(CXX) $(CXXFLAGS) $(DEPFLAGS) $(PLAY_GL_FLAGS) -c -o $@ $<

$(PLAY_SW_DIR)/%.o: backends/sdl/%.cpp
	@mkdir -p $(@D)
	$(CXX) $(CXXFLAGS) $(DEPFLAGS) $(PLAY_SW_FLAGS) -c -o $@ $<
$(PLAY_VK_DIR)/%.o: backends/sdl/%.cpp | $(VK_SHADERS)
	@mkdir -p $(@D)
	$(CXX) $(CXXFLAGS) $(DEPFLAGS) $(PLAY_VK_FLAGS) -c -o $@ $<
$(PLAY_VK_DIR)/vkrender.o: backends/vulkan/vkrender.cpp | $(VK_SHADERS)
	@mkdir -p $(@D)
	$(CXX) $(CXXFLAGS) $(DEPFLAGS) $(PLAY_VK_FLAGS) -c -o $@ $<
$(PLAY_GL_DIR)/%.o: backends/sdl/%.cpp
	@mkdir -p $(@D)
	$(CXX) $(CXXFLAGS) $(DEPFLAGS) $(PLAY_GL_FLAGS) -c -o $@ $<
$(PLAY_GL_DIR)/glesrender.o: backends/gles/glesrender.cpp
	@mkdir -p $(@D)
	$(CXX) $(CXXFLAGS) $(DEPFLAGS) $(PLAY_GL_FLAGS) -c -o $@ $<

ifneq ($(SDL_PKG),)
ifeq ($(VK_PKG)$(GLSLC),)
$(PLAY_BIN): $(PLAY_SW_OBJS) $(SRCOBJS) $(INSTR_STAMP)
	@mkdir -p $(@D)
	$(CXX) $(CXXFLAGS) -o $@ $(filter %.o,$^) $(SDL_LIBS)
PLAY_WITH := $(SDL_PKG) (no Vulkan - software renderer only)
else
$(PLAY_BIN): $(PLAY_VK_OBJS) $(PLAY_VK_DIR)/vkrender.o $(SRCOBJS) $(INSTR_STAMP)
	@mkdir -p $(@D)
	$(CXX) $(CXXFLAGS) -o $@ $(filter %.o,$^) $(SDL_LIBS) $(VK_LIBS)
PLAY_WITH := $(SDL_PKG) + $(VK_PKG)
endif
endif

# THE RELEASE BUILD (todo/debug-tools.md): the viewer with EVERY debugging
# aid compiled out - the profiler (`OMK_PROFILE=0`: its probes, the pause,
# the capture) and the instruments (`INSTRUMENTS=0`) - into its own object
# tree and binary, so it never mixes with the development build's objects
# (make does not track flags). `verify.py: engine: release build` holds it to
# having none of them.
# Its flags are STAMPED: make does not track flags, so a changed release flag
# would otherwise link the old objects (it did, 2026-10-04) - a different
# stamp wipes the release object tree first.
RELEASE_FLAGS := $(CXXFLAGS) -DOMK_PROFILE=0
.PHONY: release
release:
	@if [ "$$(cat build/obj-release/.flags 2>/dev/null)" != "$(RELEASE_FLAGS)" ]; then \
	    rm -rf build/obj-release; mkdir -p build/obj-release; \
	    echo "$(RELEASE_FLAGS)" > build/obj-release/.flags; fi
	$(MAKE) play OBJDIR=build/obj-release PLAY_BIN=build/release/omk-play INSTRUMENTS=0 \
	    CXXFLAGS="$(RELEASE_FLAGS)"

# THE VIEWERS WITHOUT THE REMASTER (`REMASTER=0`): what the Vita, the 3DS and
# the classic Mac build, on this machine - its own object tree and binaries
# (build/obj-noremaster, build/noremaster/), so it never mixes with the
# development build. `verify.py: engine: remaster switch`.
.PHONY: noremaster
# ...and without VR, as every port without the remaster builds (the Vita,
# the 3DS, the classic Mac): what this build stands for is theirs
noremaster:
	$(MAKE) play play-gles REMASTER=0 VR=0 OBJDIR=build/obj-noremaster PLAY_BIN=build/noremaster/omk-play \
	    PLAY_GL_BIN=build/noremaster/omk-play-gles

# ---------------------------------------------------------------- HARDENED
#
# `make hardened`: every tool again, with the standard library's own bounds
# checks on - libc++'s hardening mode, or libstdc++'s assertions - so an
# out-of-range `subspan`, `operator[]` or `front()` TRAPS where the normal
# build reads past the buffer and carries on. The code audit of 2026-10-07
# found five readers whose guard a crafted file wrapped; this is the switch
# that turns that whole class into a crash at the faulty access instead of a
# hunt. Its own objects and binaries (build/obj-hardened, build/hardened/),
# so it never mixes with the normal build. `verify.py: engine: hardened`.
HARDEN_FLAGS := $(CXXFLAGS) -D_LIBCPP_HARDENING_MODE=_LIBCPP_HARDENING_MODE_FAST \
                -D_GLIBCXX_ASSERTIONS
# make does not track flags, so the tree records the ones it was built with
# and a change empties it - written AFTER the build, because the sub-make's
# own VR stamp empties a directory that does not carry one yet.
hardened:
	@if [ "$$(cat build/obj-hardened/.flags 2>/dev/null)" != "$(HARDEN_FLAGS)" ]; then \
	    rm -rf build/obj-hardened build/hardened; fi
	$(MAKE) $(patsubst build/%,build/hardened/%,$(BINS)) OBJDIR=build/obj-hardened \
	    CXXFLAGS="$(HARDEN_FLAGS)"
	@echo "$(HARDEN_FLAGS)" > build/obj-hardened/.flags

build/hardened/%: $(OBJDIR)/tools/%.o $(SRCOBJS)
	@mkdir -p $(@D)
	$(CXX) $(CXXFLAGS) -o $@ $^

.PHONY: hardened

.PHONY: play
play: $(if $(SDL_PKG),$(PLAY_BIN))
ifeq ($(SDL_PKG),)
	@echo "no SDL found (pkg-config sdl3 or sdl2) - the frontend is optional;"
	@echo "everything else builds and the suite passes without it (PORTING A8)."
else
	@echo "built $(PLAY_BIN) against $(PLAY_WITH)"
endif

# ------------------------------------------------------------ THE MACOS APP
#
# `make app`: `build/OMK.app`, the same `omk-play` inside a bundle whose
# Info.plist (`backends/sdl/OMK-Info.plist`) says it is a GAME - which a bare
# binary cannot, so macOS never offers it Game Mode (the highest CPU and GPU
# priority when the app is frontmost and full screen, F11). Run it as
# `build/OMK.app/Contents/MacOS/omk-play ARGS` or `open build/OMK.app --args`.
# Optional, macOS only; the checks run the bare binary.
.PHONY: app
app: play
ifeq ($(shell uname),Darwin)
	@mkdir -p build/OMK.app/Contents/MacOS
	@cp backends/sdl/OMK-Info.plist build/OMK.app/Contents/Info.plist
	@cp $(PLAY_BIN) build/OMK.app/Contents/MacOS/omk-play
	@echo "built build/OMK.app around $(PLAY_BIN) - Game Mode eligible full screen"
else
	@echo "make app: macOS only"
endif

# ---------------------------------------------------------------- WINDOWS
#
# `make windows`: the viewer cross-compiled with mingw-w64 (x86_64), into
# build/windows/ with SDL3.dll beside it - its own object tree, like `release`.
# With glslc and the Vulkan headers here it is the Vulkan build, otherwise the
# software one. `make windows-tools` builds every tool the same way.
# Optional like SDL: without the compiler or SDL it says so and exits 0.
#
# SDL is its mingw package, looked for in WIN_SDL; `make windows-sdl` downloads
# the pinned release there and checks its SHA-256. The mingw runtime is linked
# in (`-static`), so SDL3.dll is the only file to ship; vulkan-1.dll is the
# graphics driver's.
WIN_CXX     ?= x86_64-w64-mingw32-g++
WIN_DLLTOOL ?= x86_64-w64-mingw32-dlltool
WIN_SDL_VERSION := 3.4.18
WIN_SDL_SHA256  := 049b9dd711e3fb3f8d84feb998dfec54a75e17cf539c4a80ff4d058d839771cf
WIN_SDL     ?= build/windows-sdl/SDL3-$(WIN_SDL_VERSION)/x86_64-w64-mingw32
WIN_HAVE_CXX := $(shell command -v $(WIN_CXX) 2>/dev/null)
# the Vulkan headers ALONE: a host include directory that also holds the host's
# own libc headers must never reach the cross compiler
WIN_VK_INC  := $(if $(GLSLC),$(patsubst %/vulkan/vulkan_core.h,%,$(firstword $(wildcard \
                 $(addsuffix /vulkan/vulkan_core.h,$(patsubst -I%,%,$(filter -I%,$(VK_CFLAGS))) /usr/include)))))
WIN_FLAGS   := $(CXXFLAGS) -static
WIN_MAKE     = $(MAKE) CXX=$(WIN_CXX) OBJDIR=build/obj-windows CXXFLAGS="$(WIN_FLAGS)"

.PHONY: windows windows-tools windows-sdl
windows-sdl:
	@mkdir -p build/windows-sdl
	curl -fsSL -o build/windows-sdl/sdl.tar.gz https://github.com/libsdl-org/SDL/releases/download/release-$(WIN_SDL_VERSION)/SDL3-devel-$(WIN_SDL_VERSION)-mingw.tar.gz
	cd build/windows-sdl && echo "$(WIN_SDL_SHA256)  sdl.tar.gz" | { shasum -a 256 -c - || sha256sum -c -; } && tar xzf sdl.tar.gz

windows:
ifeq ($(WIN_HAVE_CXX),)
	@echo "no $(WIN_CXX) - the Windows build is optional (brew install mingw-w64)."
else ifeq ($(wildcard $(WIN_SDL)/lib/libSDL3.dll.a),)
	@echo "no SDL3 for mingw at WIN_SDL=$(WIN_SDL) - 'make windows-sdl' fetches it."
else
	@mkdir -p build/windows
ifneq ($(WIN_VK_INC),)
	@# the import library, from the header's own prototypes: no Windows SDK needed
	@rm -rf build/windows-vk && mkdir -p build/windows-vk/include
	@cp -RL $(WIN_VK_INC)/vulkan $(WIN_VK_INC)/vk_video build/windows-vk/include/
	@{ echo "LIBRARY vulkan-1.dll"; echo EXPORTS; \
	   grep -oE 'VKAPI_CALL vk[A-Za-z0-9]+' build/windows-vk/include/vulkan/vulkan_core.h | \
	   sed 's/.* //' | sort -u; } > build/windows-vk/vulkan-1.def
	@$(WIN_DLLTOOL) -d build/windows-vk/vulkan-1.def -l build/windows-vk/libvulkan-1.a
endif
	$(WIN_MAKE) play PLAY_BIN=build/windows/omk-play.exe \
	    SDL_PKG=sdl3 SDL_CFLAGS=-I$(WIN_SDL)/include SDL_LIBS=$(WIN_SDL)/lib/libSDL3.dll.a \
	    $(if $(WIN_VK_INC),VK_PKG=vulkan VK_CFLAGS=-Ibuild/windows-vk/include \
	        VK_LIBS=build/windows-vk/libvulkan-1.a,VK_PKG= GLSLC=)
	@cp $(WIN_SDL)/bin/SDL3.dll build/windows/
endif

windows-tools:
ifeq ($(WIN_HAVE_CXX),)
	@echo "no $(WIN_CXX) - the Windows build is optional (brew install mingw-w64)."
else
	$(WIN_MAKE) $(patsubst build/%,build/windows/%.exe,$(BINS))
endif

build/windows/%.exe: $(OBJDIR)/tools/%.o $(SRCOBJS)
	@mkdir -p $(@D)
	$(CXX) $(CXXFLAGS) -o $@ $^

# ------------------------------------------------------------ THE PS VITA
#
# `todo/vita-port.md`. The same rule as SDL and Vulkan: OPTIONAL, never in
# `all`, and a machine without the SDK prints why and exits 0 (A8 rule 1).
# The build itself is CMake, because VitaSDK ships its packaging (SELF, VPK)
# as CMake functions; this target only drives it, so `make vita` is the one
# command every host uses. The build directory persists, so a second run
# recompiles only what changed.
#
# **Keep it compiling.** The Vita's newlib does not pull in what the host's
# headers do transitively (`<cmath>` was missing from two sources the first
# time), so a change can build here and break there without anything saying so
# - which is what `verify.py: engine: vita build` is for.
VITASDK_DIR := $(or $(VITASDK),$(wildcard $(HOME)/vitasdk))

.PHONY: vita
vita:
ifeq ($(wildcard $(VITASDK_DIR)/share/vita.toolchain.cmake),)
	@echo "no VitaSDK found (\$$VITASDK or ~/vitasdk) - the Vita build is optional;"
	@echo "everything else builds and the suite passes without it (todo/vita-port.md)."
else ifeq ($(wildcard $(VITASDK_DIR)/arm-vita-eabi/include/psp2/avplayer.h),)
	@echo "the VitaSDK at $(VITASDK_DIR) is too old (no psp2/avplayer.h, and a vitaGL"
	@echo "whose vglInitExtended predates the port); point \$$VITASDK at a current one,"
	@echo "e.g. VITASDK=~/vitasdk make vita, and rm -rf build/vita-cmake (it caches the toolchain)"
	@exit 1
else
	@mkdir -p build/vita
	VITASDK=$(VITASDK_DIR) PATH="$(VITASDK_DIR)/bin:$$PATH" \
	    cmake -S backends/vita -B build/vita-cmake >/dev/null
	VITASDK=$(VITASDK_DIR) PATH="$(VITASDK_DIR)/bin:$$PATH" \
	    cmake --build build/vita-cmake -j$(NPROC)
	cp build/vita-cmake/omk_bench.vpk build/vita-cmake/omk_smoke.vpk \
	    build/vita-cmake/omk_vita.vpk build/vita/
	@echo "built build/vita/omk_vita.vpk (the game), omk_bench.vpk and omk_smoke.vpk"
endif

# THE CLASSIC MAC OS BUILD (`todo/classic-mac-port-1999.md` step 5): Carbon,
# one PEF binary for Mac OS 9 and Mac OS X on PowerPC, with Retro68's
# toolchain. Optional like the Vita's: `make` and the suite never need it.
# `RETRO68` is Retro68's install (the directory holding bin/ and
# powerpc-apple-macos/); nothing here names a machine's path.
#
#     make classic RETRO68=<retro68>
#
# Today it builds `OMKBoot` - `tools/omk.cpp`, the engine booted headless, as
# an application (`backends/classic/`) - into build/classic/.
.PHONY: classic
classic:
ifeq ($(wildcard $(RETRO68)/powerpc-apple-macos/cmake/retrocarbon.toolchain.cmake),)
	@echo "no Retro68 at RETRO68=$(RETRO68) - the classic Mac build is optional;"
	@echo "everything else builds and the suite passes without it (todo/classic-mac-port-1999.md)."
else
	cmake -S backends/classic -B build/classic \
	    -DCMAKE_TOOLCHAIN_FILE=$(RETRO68)/powerpc-apple-macos/cmake/retrocarbon.toolchain.cmake >/dev/null
	cmake --build build/classic -j$(NPROC)
	@echo "built build/classic/OMKBoot.APPL (and .bin, MacBinary) - the engine booted, for Mac OS 9 and Tiger"
endif

# THE CLASSIC RELEASE BUILD (todo/debug-tools.md): -DOMK_RELEASE=ON - no
# profiler and no memory counter - into build/classic-release.
.PHONY: classic-release
classic-release:
ifeq ($(wildcard $(RETRO68)/powerpc-apple-macos/cmake/retrocarbon.toolchain.cmake),)
	@echo "no Retro68 at RETRO68=$(RETRO68) - the classic Mac build is optional."
else
	cmake -S backends/classic -B build/classic-release -DOMK_RELEASE=ON \
	    -DCMAKE_TOOLCHAIN_FILE=$(RETRO68)/powerpc-apple-macos/cmake/retrocarbon.toolchain.cmake >/dev/null
	cmake --build build/classic-release -j$(NPROC)
	@echo "built build/classic-release/OMKPlay.APPL - no profiler, no memory counter"
endif

# THE SAME, WITH `OMK_VITA_TUNE` (todo/optimization.md step 20): Cortex-A9
# scheduling and LTO, into build/vita-tuned/ so the two can be laid side by
# side on a console. Same title ids: installing one replaces the other.
# THE VITA RELEASE BUILD (todo/debug-tools.md): -DOMK_RELEASE=ON - no
# profiler, no instruments - beside the default, into build/vita-release/.
.PHONY: vita-release
vita-release:
ifeq ($(wildcard $(VITASDK_DIR)/share/vita.toolchain.cmake),)
	@echo "no VitaSDK found (\$$VITASDK or ~/vitasdk) - the Vita build is optional."
else
	@mkdir -p build/vita-release
	VITASDK=$(VITASDK_DIR) PATH="$(VITASDK_DIR)/bin:$$PATH" \
	    cmake -S backends/vita -B build/vita-release-cmake -DOMK_RELEASE=ON >/dev/null
	VITASDK=$(VITASDK_DIR) PATH="$(VITASDK_DIR)/bin:$$PATH" \
	    cmake --build build/vita-release-cmake -j$(NPROC)
	cp build/vita-release-cmake/omk_vita.vpk build/vita-release/
	@echo "built build/vita-release/omk_vita.vpk - no profiler, no instruments"
endif

.PHONY: vita-tuned
vita-tuned:
ifeq ($(wildcard $(VITASDK_DIR)/share/vita.toolchain.cmake),)
	@echo "no VitaSDK found (\$$VITASDK or ~/vitasdk) - the Vita build is optional."
else
	@mkdir -p build/vita-tuned
	VITASDK=$(VITASDK_DIR) PATH="$(VITASDK_DIR)/bin:$$PATH" \
	    cmake -S backends/vita -B build/vita-tuned-cmake -DOMK_VITA_TUNE=ON -DOMK_VITA_TAG=tuned >/dev/null
	VITASDK=$(VITASDK_DIR) PATH="$(VITASDK_DIR)/bin:$$PATH" \
	    cmake --build build/vita-tuned-cmake -j$(NPROC)
	cp build/vita-tuned-cmake/omk_bench.vpk build/vita-tuned-cmake/omk_smoke.vpk \
	    build/vita-tuned-cmake/omk_vita.vpk build/vita-tuned/
	@echo "built build/vita-tuned/ (Cortex-A9 scheduling + LTO): omk_vita.vpk, omk_bench.vpk, omk_smoke.vpk"
endif

# A VITA VARIANT, installed BESIDE the game under its own title id, to be laid
# against it by the bench (todo/vita-port.md "The bench"):
#     make vita-variant TAG=o3 TITLE=OMKE00003 VARIANT_ARGS="-DOMK_VITA_OPT=-O3"
.PHONY: vita-variant
vita-variant:
ifeq ($(wildcard $(VITASDK_DIR)/share/vita.toolchain.cmake),)
	@echo "no VitaSDK found (\$$VITASDK or ~/vitasdk) - the Vita build is optional."
else
	@test -n "$(TAG)" -a -n "$(TITLE)" || { echo "make vita-variant TAG=name TITLE=OMKE0000N [VARIANT_ARGS=...]"; exit 1; }
	@mkdir -p build/vita-$(TAG)
	VITASDK=$(VITASDK_DIR) PATH="$(VITASDK_DIR)/bin:$$PATH" \
	    cmake -S backends/vita -B build/vita-$(TAG)-cmake -DOMK_VITA_TAG=$(TAG) -DOMK_VITA_TITLE=$(TITLE) $(VARIANT_ARGS) >/dev/null
	VITASDK=$(VITASDK_DIR) PATH="$(VITASDK_DIR)/bin:$$PATH" \
	    cmake --build build/vita-$(TAG)-cmake -j$(NPROC)
	cp build/vita-$(TAG)-cmake/omk_vita.vpk build/vita-$(TAG)/omk_vita-$(TAG).vpk
	@echo "built build/vita-$(TAG)/omk_vita-$(TAG).vpk ($(TITLE))"
endif

# THE VITA ON LIBGXM (`todo/gxm.md`): the native renderer, no vitaGL - a
# variant beside the game, title OMKE00004, into build/vita-gxm/.
.PHONY: vita-gxm
vita-gxm:
	$(MAKE) vita-variant TAG=gxm TITLE=OMKE00004 VARIANT_ARGS="-DOMK_VITA_GXM=ON"

# THE NINTENDO SWITCH BUILD (`todo/switch-port.md` S1): devkitA64 + libnx,
# SDL2 and Mesa from devkitPro's portlibs, `backends/switch/CMakeLists.txt`,
# one NRO for hbmenu. Optional like the Vita's: `make` and the suite never
# need it. Two routes, the first found wins:
#
#   native   `$DEVKITPRO` (default /opt/devkitpro) holding devkitA64 and
#            libnx - a devkitPro pacman install (`switch-dev switch-sdl2
#            switch-mesa`)
#   docker   devkitPro's own image, PINNED below, through whatever Docker
#            daemon `$DOCKER_HOST` names (on the M1, a colima VM inside the
#            external omk-devtools image - `todo/switch-port.md` §0). The
#            repo is mounted at its own path, so CMake's absolute paths are
#            the host's. The daemon is not started here: a stopped VM is
#            "no toolchain".
#
#     make switch-release    -> build/switch-release/omk.nro (OMK_RELEASE)
#     make switch            -> build/switch/omk.nro: GLES AND deko3d, `[OMK] renderer` choosing
#     make switch-deko       -> build/switch-deko/omk.nro (deko3d alone, `todo/deko3d.md`)
#
# **Keep it compiling**: `verify.py: engine: switch build`.
SWITCH_IMAGE ?= devkitpro/devkita64@sha256:1fc388c3a0d34bd2045a6dadcb1020e069d5f876a187fd705de14b4440c00282
SWITCH_DKP := $(or $(DEVKITPRO),/opt/devkitpro)
SWITCH_NATIVE := $(wildcard $(SWITCH_DKP)/devkitA64/bin/aarch64-none-elf-g++)
REPO_ROOT := $(abspath $(CURDIR)/..)
# $(1) the CMake build directory, $(2) the output directory, $(3) extra definitions
ifneq ($(SWITCH_NATIVE),)
switch_cmake = DEVKITPRO=$(SWITCH_DKP) cmake -S backends/switch -B $(1)-native \
	    -DCMAKE_TOOLCHAIN_FILE=$(SWITCH_DKP)/cmake/Switch.cmake $(3) >/dev/null && \
	DEVKITPRO=$(SWITCH_DKP) cmake --build $(1)-native -j$(NPROC) && \
	cp $(1)-native/omk.nro $(2)/
else
switch_cmake = docker run --rm --user "$$(id -u):$$(id -g)" -v "$(REPO_ROOT):$(REPO_ROOT)" \
	    -w "$(CURDIR)" $(SWITCH_IMAGE) sh -c 'cmake -S backends/switch -B $(1)-docker \
	    -DCMAKE_TOOLCHAIN_FILE=/opt/devkitpro/cmake/Switch.cmake $(3) >/dev/null && \
	    cmake --build $(1)-docker -j$(NPROC)' && \
	cp $(1)-docker/omk.nro $(2)/
endif
SWITCH_HAVE = $(or $(SWITCH_NATIVE),$(shell docker info >/dev/null 2>&1 && echo docker))

.PHONY: switch switch-release switch-deko
switch:
ifeq ($(SWITCH_HAVE),)
	@echo "no Switch toolchain (devkitA64 under \$$DEVKITPRO, or a running Docker daemon"
	@echo "for $(SWITCH_IMAGE)) - the Switch build is optional;"
	@echo "everything else builds and the suite passes without it (todo/switch-port.md)."
else
	@mkdir -p build/switch
	$(call switch_cmake,build/switch-cmake,build/switch,)
	@echo "built build/switch/omk.nro ($(if $(SWITCH_NATIVE),native devkitA64,docker image))"
endif

switch-release:
ifeq ($(SWITCH_HAVE),)
	@echo "no Switch toolchain - the Switch build is optional (todo/switch-port.md)."
else
	@mkdir -p build/switch-release
	$(call switch_cmake,build/switch-release-cmake,build/switch-release,-DOMK_RELEASE=ON)
	@echo "built build/switch-release/omk.nro - no profiler, no instruments"
endif

# ...and with DEKO3D, the console's own GPU API, in place of GLES through Mesa
# (`todo/deko3d.md`): its own NRO, beside the default one until it has proved
# itself on the console. `DEKO_DEBUG=1` links deko3d's validated library.
switch-deko:
ifeq ($(SWITCH_HAVE),)
	@echo "no Switch toolchain - the Switch build is optional (todo/switch-port.md)."
else
	@mkdir -p build/switch-deko
	$(call switch_cmake,build/switch-deko-cmake,build/switch-deko,-DOMK_DEKO3D=ON -DOMK_DEKO3D_DEBUG=$(if $(DEKO_DEBUG),ON,OFF))
	@echo "built build/switch-deko/omk.nro - the deko3d backend (todo/deko3d.md)"
endif

# The Vita bench on THIS machine - the same source, so a device run divides
# by it (`backends/vita/bench_main.cpp`). Needs nothing installed.
build/vita_bench: backends/vita/bench_main.cpp $(SRCOBJS)
	@mkdir -p $(@D)
	$(CXX) $(CXXFLAGS) -o $@ backends/vita/bench_main.cpp $(SRCOBJS)

# The Vita's printf format rewrite (`backends/vita/c99format.h`), on the host.
build/vita_c99format_test: backends/vita/c99format_test.cpp backends/vita/c99format.h
	@mkdir -p $(@D)
	$(CXX) $(CXXFLAGS) -Ibackends/vita -o $@ backends/vita/c99format_test.cpp

# The Vita's bench plan (`backends/vita/benchplan.h`), on the host.
build/vita_benchplan_test: backends/vita/benchplan_test.cpp backends/vita/benchplan.h
	@mkdir -p $(@D)
	$(CXX) $(CXXFLAGS) -Ibackends/vita -o $@ backends/vita/benchplan_test.cpp

# The submit's time split (`src/platform/glcount.h`), on the host.
build/vita_glcount_test: backends/vita/glcount_test.cpp src/platform/glcount.cpp src/platform/glcount.h
	@mkdir -p $(@D)
	$(CXX) $(CXXFLAGS) -Isrc -o $@ backends/vita/glcount_test.cpp src/platform/glcount.cpp

# The GLES2 backend against the software reference, headless. macOS only: it
# makes its GL context with CGL, and the legacy OpenGL framework is always
# there, so it needs nothing installed either. Elsewhere it says so.
UNAME_S := $(shell uname -s)
.PHONY: gles-probe
ifeq ($(UNAME_S),Darwin)
gles-probe: build/gles_probe
else
gles-probe:
	@echo "gles-probe makes its context with CGL (macOS); on this host it is skipped."
endif

# The SDL frontend's pads, driven with SDL's virtual joysticks: `verify.py: engine:
# pads`. Needs SDL, so it is out of the default set (A1/A8 rule 1).
build/pad_probe: tools/pad_probe.cpp backends/sdl/sdlfront.cpp $(SRCOBJS)
	$(CXX) $(CXXFLAGS) $(SDL_CFLAGS) $(SDL_DEFS) -Ibackends/sdl -o $@ tools/pad_probe.cpp backends/sdl/sdlfront.cpp $(SRCOBJS) $(SDL_LIBS)

# (the .inl files too: the remaster's half is included by glesrender.cpp - a
# probe built before an edit to them tested the old code, 2026-12-19)
build/gles_probe: backends/gles/gles_probe.cpp backends/gles/glesrender.cpp $(wildcard backends/gles/*.inl) $(SRCOBJS)
	@mkdir -p $(@D)
	$(CXX) $(CXXFLAGS) -o $@ backends/gles/gles_probe.cpp \
	    backends/gles/glesrender.cpp $(SRCOBJS) -framework OpenGL

# THE GAME THROUGH THE GLES2 BACKEND on this machine - the Vita's renderer,
# drawn in a desktop window (macOS's legacy GL 2.1; `-lGLESv2` elsewhere).
# Optional like `play`, and needs SDL the same way. `build/omk-play-gles`.
GL_LIBS := $(if $(filter Darwin,$(UNAME_S)),-framework OpenGL,-lGLESv2)
ifneq ($(SDL_PKG),)
PLAY_GL_BIN ?= build/omk-play-gles
$(PLAY_GL_BIN): $(PLAY_GL_OBJS) $(PLAY_GL_DIR)/glesrender.o $(SRCOBJS) $(INSTR_STAMP)
	@mkdir -p $(@D)
	$(CXX) $(CXXFLAGS) -o $@ $(filter %.o,$^) $(SDL_LIBS) $(GL_LIBS)
endif

.PHONY: play-gles
play-gles: $(if $(SDL_PKG),$(PLAY_GL_BIN))
ifeq ($(SDL_PKG),)
	@echo "no SDL found - the GLES frontend is optional (PORTING A8)."
else
	@echo "built $(PLAY_GL_BIN) against $(SDL_PKG) + GL"
endif

# One object per source. The mkdir is in the recipe rather than an order-only
# prerequisite so a new subsystem directory needs no edit here either.
$(OBJDIR)/%.o: %.cpp
	@mkdir -p $(@D)
	$(CXX) $(CXXFLAGS) $(DEPFLAGS) -c -o $@ $<

# A tool is its own object plus every engine object. Linking them all is what
# the old rule did by recompiling them all; the linker drops what a tool does
# not reference, so the binaries are the same.
build/%: $(OBJDIR)/tools/%.o $(SRCOBJS)
	@mkdir -p $(@D)
	$(CXX) $(CXXFLAGS) -o $@ $^

-include $(DEPS) $(PLAY_DEPS)

clean:
	rm -rf build

.PHONY: all clean
.SUFFIXES:
