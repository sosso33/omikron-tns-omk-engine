# SPDX-License-Identifier: GPL-3.0-or-later
# THE PS VITA BUILD - `todo/vita-port.md`. VitaSDK, CMake, one VPK a target.
#
#     export VITASDK=~/vitasdk PATH=$VITASDK/bin:$PATH   # vdpm's bootstrap
#     vdpm install vitaGL vitaShaRK libmathneon sdl2_vitagl
#     cmake -S engine/backends/vita -B build-vita
#     cmake --build build-vita -j
#
# THIS IS NOT THE MAKEFILE'S BUILD, and must not become a dependency of it:
# `make` with nothing installed builds every tool and passes the suite
# (`PORTING` A8 rule 1). It lives under `backends/`, which the Makefile does
# not glob, and it compiles the SAME `src/*/*.cpp` the host does - the port is
# one source tree, not a fork.
#
# Three targets, in the order the plan runs them:
#
#   omk_bench   `bench_main.cpp`  - the device factor. CPU only; needs nothing
#                                   but the SDK. Run it FIRST (`handoff-vita.md`
#                                   §2 item 6: measure before optimising).
#   omk_smoke   `smoke_main.cpp`  - one set through the GLES2 backend on
#                                   vitaGL. Needs vitaGL, and on the device the
#                                   shader compiler, `ur0:data/libshacccg.suprx`.
#   omk_vita    `play.cpp`        - THE GAME, through `vita_main.cpp`, on the
#                                   GLES backend and SDL2 on vitaGL. ON by
#                                   default; `-DOMK_VITA_GAME=OFF` skips it.
#
# Built against VitaSDK 2026.08 (GCC 15.2) on 2026-09-18: `omk_bench` and
# `omk_smoke` link and package. Neither has yet run on a console.
cmake_minimum_required(VERSION 3.16)

if(NOT DEFINED CMAKE_TOOLCHAIN_FILE)
  if(DEFINED ENV{VITASDK})
    set(CMAKE_TOOLCHAIN_FILE "$ENV{VITASDK}/share/vita.toolchain.cmake" CACHE PATH "toolchain file")
  else()
    message(FATAL_ERROR "Please define VITASDK to point to your SDK path!")
  endif()
endif()

project(omk_vita CXX C)
include("$ENV{VITASDK}/share/vita.cmake" REQUIRED)

option(OMK_VITA_GAME "build the game itself (omk_vita.vpk)" ON)

# A VARIANT (`make vita-variant TAG=...`, todo/vita-port.md "The bench"): its
# tag names its bench reports, its own title id lets it sit beside the game's.
set(OMK_VITA_TAG "default" CACHE STRING "the build's name in the bench reports")
set(OMK_VITA_TITLE "OMKE00001" CACHE STRING "the game's title id")
set(OMK_VITA_OPT "-O3" CACHE STRING "the optimization level")
if(OMK_VITA_TAG STREQUAL "default")
  set(VITA_APP_NAME "OMK")
else()
  set(VITA_APP_NAME "OMK ${OMK_VITA_TAG}")
endif()
set(VITA_VERSION  "00.01")
# A homebrew title id: four letters and five digits, unique on the device.
set(OMK_TITLE_BENCH "OMKB00001")
set(OMK_TITLE_SMOKE "OMKS00001")
set(OMK_TITLE_GAME  "${OMK_VITA_TITLE}")

set(ENGINE ${CMAKE_CURRENT_SOURCE_DIR}/../..)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
# -O3 (the host builds at -O2): 6.4 ms a frame off the sneak on a console, the
# same passes measured (todo/vita-port.md "The bench"). The A9 has NEON, which the compiler may use for the
# float loops. `-ffp-contract=off` keeps FMA contraction from changing a
# float result against the host's - the bench's hash is only comparable across
# machines if both compute the same operations (`bench_main.cpp`).
set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} ${OMK_VITA_OPT} -Wall -Wextra -Wshadow -mfpu=neon -mfloat-abi=hard -ffp-contract=off")
# `-DOMK_VITA_ASSERTS=ON`: libstdc++'s bounds checks (vector / string / span
# indexing), so an out-of-range write ABORTS at its line with a message instead
# of corrupting newlib's heap silently - the Vita has no sanitizer.
# `-DOMK_VITA_TUNE=ON` (todo/optimization.md step 20): schedule for the
# console's own core (`-mcpu=cortex-a9`, which the defaults above do not name -
# they target generic ARMv7) and link-time optimisation. Neither changes a
# float result: `-ffp-contract=off` stays, and neither flag licenses the
# compiler to reassociate. OFF by default until a console run says it is
# faster; `make vita-tuned` builds it beside the default into its own folder.
option(OMK_VITA_TUNE "Cortex-A9 scheduling and LTO" OFF)
if(OMK_VITA_TUNE)
  set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -mcpu=cortex-a9 -mtune=cortex-a9 -flto")
  set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -mcpu=cortex-a9 -mtune=cortex-a9 -flto")
  set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} -flto -mcpu=cortex-a9")
endif()
option(OMK_VITA_ASSERTS "libstdc++ bounds checks, for hunting a heap overwrite" OFF)
if(OMK_VITA_ASSERTS)
  set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -D_GLIBCXX_ASSERTIONS")
endif()
# ROOM FOR THE SCE DATA. `vita-elf-create` appends the module's import stubs
# at the END of the code segment, and the data segment starts at the next
# 64 KiB boundary after it - so whether they fit is luck of where the code
# ends. The game missed by 3.9 KiB on 2026-09-18 ("Cannot allocate 4280 bytes
# for SCE data at end of segment 0; segment 1 overlaps"; the same fault as
# vitasdk/buildscripts#186). The SDK's own linker script reserves
# `__sce_headroom` bytes there when the symbol is defined; 16 KiB, for every
# target, so a build cannot start failing because some code grew.
set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} -Wl,--defsym,__sce_headroom=0x4000")
# `%zu` - the VitaSDK's newlib has no C99 printf formats, so `%zu` prints "zu"
# and shifts every later argument (found in Vita3K, 2026-09-18; a `%s` after
# it reads a size as a pointer). Every target links `printf_c99.cpp` and routes
# the printf family through it (`c99format.h`).
set(OMK_PRINTF_WRAP printf fprintf snprintf sprintf vprintf vfprintf vsnprintf vsprintf puts putchar)
foreach(fn ${OMK_PRINTF_WRAP})
  set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} -Wl,--wrap=${fn}")
endforeach()
set(OMK_VITA_COMMON ${CMAKE_CURRENT_SOURCE_DIR}/printf_c99.cpp)
# With LTO the `__wrap_*` definitions would stay LTO bitcode, which `--wrap`
# resolves against too late ("undefined reference to `__wrap_printf'", the
# first tuned link, 2026-09-29): that one file is compiled to a real object.
if(OMK_VITA_TUNE)
  set_source_files_properties(${CMAKE_CURRENT_SOURCE_DIR}/printf_c99.cpp
                              PROPERTIES COMPILE_OPTIONS "-fno-lto")
endif()

# THE REMASTER (`engine/Makefile`'s REMASTER, `todo/remaster.md` "The Vita's
# pack"), since 2026-12-18: the texture pack in BC1/BC3, the city grades (in the
# present pass) and the films as H.264 - the rest of it held at 0 by the
# Vita's preset (`settings.h` kRemasterPreset). Its frontend half is
# `backends/remaster/`, its GLES half included by `glesrender.cpp`; the
# modules in `src/` compile empty without it, so the engine takes it too.
add_compile_definitions(OMK_REMASTER=1)
file(GLOB OMK_REMASTER_SRC ${ENGINE}/backends/remaster/*.cpp)

# ---- the engine: every ported source, exactly the Makefile's glob
file(GLOB OMK_SRC ${ENGINE}/src/*/*.cpp)
add_library(omk_engine STATIC ${OMK_SRC})
target_include_directories(omk_engine PUBLIC ${ENGINE}/src ${ENGINE}/third_party)
# `platform/threads.cpp` picks its Vita half on `__vita__`, which the SDK's
# compiler defines; OMK_THREADS stays 1.

# ---- omk_bench: the device factor
add_executable(omk_bench ${CMAKE_CURRENT_SOURCE_DIR}/bench_main.cpp ${OMK_VITA_COMMON})
target_link_libraries(omk_bench omk_engine ScePower_stub)
vita_create_self(omk_bench.self omk_bench UNSAFE)
vita_create_vpk(omk_bench.vpk ${OMK_TITLE_BENCH} omk_bench.self
  VERSION ${VITA_VERSION} NAME "OMK bench")

# ---- omk_smoke: the GLES2 backend on vitaGL
# vitaGL: OUR build when `scripts/vita-vitagl.sh` has made one - the SDK's has
# a boot splash that opens a second sceGxm context, which Vita3K refuses, so
# nothing built on it runs in the emulator - and the SDK's otherwise.
set(OMK_VITAGL ${ENGINE}/build/vitagl/libvitaGL.a)
if(EXISTS ${OMK_VITAGL})
  # ...and built by the recipe AS IT IS NOW (`omk-recipe.stamp`, written by the
  # script): a library from before a patch was added would link and ship
  # without it, silently.
  set(OMK_VITAGL_STAMP "")
  if(EXISTS ${ENGINE}/build/vitagl/omk-recipe.stamp)
    file(READ ${ENGINE}/build/vitagl/omk-recipe.stamp OMK_VITAGL_STAMP)
  endif()
  file(SHA256 ${ENGINE}/../scripts/vita-vitagl.sh OMK_VITAGL_SH)
  file(SHA256 ${ENGINE}/../scripts/vita-vitagl-patch.py OMK_VITAGL_PY)
  if(NOT OMK_VITAGL_STAMP STREQUAL "${OMK_VITAGL_SH}\n${OMK_VITAGL_PY}\n")
    message(FATAL_ERROR "vitaGL: ${OMK_VITAGL} was not built by the current "
            "scripts/vita-vitagl.sh and vita-vitagl-patch.py (its omk-recipe.stamp "
            "is missing or differs) - it may lack the shader-cache and the "
            "film-memory patches. Run scripts/vita-vitagl.sh, then build again.")
  endif()
  message(STATUS "vitaGL: ${OMK_VITAGL} (no splash screen; runs in Vita3K)")
else()
  set(OMK_VITAGL vitaGL)
  message(WARNING "vitaGL: the SDK's - it will NOT run in Vita3K; run scripts/vita-vitagl.sh")
endif()
set(OMK_VITAGL_LIBS
  ${OMK_VITAGL} vitashark SceShaccCgExt mathneon taihen_stub
  SceShaccCg_stub SceKernelDmacMgr_stub SceGxm_stub SceDisplay_stub
  SceSysmodule_stub SceAppMgr_stub SceCommonDialog_stub SceIme_stub
  SceCtrl_stub ScePower_stub m)
add_executable(omk_smoke ${OMK_VITA_COMMON}
  ${CMAKE_CURRENT_SOURCE_DIR}/smoke_main.cpp
  ${ENGINE}/backends/gles/glesrender.cpp)
target_link_libraries(omk_smoke omk_engine ${OMK_VITAGL_LIBS})
vita_create_self(omk_smoke.self omk_smoke UNSAFE)
vita_create_vpk(omk_smoke.vpk ${OMK_TITLE_SMOKE} omk_smoke.self
  VERSION ${VITA_VERSION} NAME "OMK smoke")

# ---- omk_vita: THE GAME - `play.cpp` through the GLES backend and SDL2 on
# vitaGL (`sdl2_vitagl`). `play.cpp` is compiled with `-Dmain=omk_play_main`
# and `vita_main.cpp` is the real entry point: a Vita title has no command
# line, so it supplies the arguments (see that file). The tables compiled into
# the exe travel IN the VPK as `app0:tables/`; the game data does not.
# THE INSTRUMENTS (todo/play-split.md S6): the harnesses, or with
# -DOMK_INSTRUMENTS=OFF their empty stubs - a build without them.
option(OMK_INSTRUMENTS "build the viewer's harnesses (--money, --fight, --board...)" ON)
# THE RELEASE BUILD (todo/debug-tools.md): every debugging aid compiled out -
# the profiler (OMK_PROFILE=0: its probes, its allocator, the pause) and the
# instruments. `make vita-release` builds it beside the default.
option(OMK_RELEASE "a release build: no profiler, no instruments" OFF)
if(OMK_RELEASE)
  add_compile_definitions(OMK_PROFILE=0)
  set(OMK_INSTRUMENTS OFF CACHE BOOL "" FORCE)
endif()
if(OMK_INSTRUMENTS)
  set(OMK_HARNESS_SRC ${ENGINE}/backends/sdl/playharness.cpp)
else()
  set(OMK_HARNESS_SRC ${ENGINE}/backends/sdl/playharness_off.cpp)
endif()
# THE NATIVE RENDERER (`todo/gxm.md`): libgxm itself, no vitaGL - the GXM
# backend (`backends/gxm/gxmrender.cpp`) and its glue (`playgpu_gxm.cpp`) in
# place of GLES's; the GL counter and the render thread, GL's, left out.
# `make vita-gxm` builds it beside the default, under its own title id.
option(OMK_VITA_GXM "the game on libgxm, not vitaGL" OFF)
if(OMK_VITA_GXM)
  set(OMK_GPU_SRC ${ENGINE}/backends/sdl/playgpu_gxm.cpp ${ENGINE}/backends/gxm/gxmrender.cpp)
  set(OMK_GL_TOOLS_SRC ${CMAKE_CURRENT_SOURCE_DIR}/vglstub_vita.cpp)   # SDL2's GL names, never reached
  set(OMK_GAME_LIBS
    SceShaccCg_stub SceGxm_stub SceDisplay_stub SceSysmodule_stub SceAppMgr_stub
    SceCommonDialog_stub SceIme_stub SceCtrl_stub ScePower_stub SceKernelDmacMgr_stub taihen_stub m)
else()
  set(OMK_GPU_SRC ${ENGINE}/backends/sdl/playgpu_gles.cpp ${ENGINE}/backends/gles/glesrender.cpp)
  set(OMK_GL_TOOLS_SRC
    ${CMAKE_CURRENT_SOURCE_DIR}/glcount_vita.cpp   # the submit's time split (platform/glcount.h)
    ${CMAKE_CURRENT_SOURCE_DIR}/glrelay_vita.cpp)  # the render thread (OMK_GL_RELAY=1)
  set(OMK_GAME_LIBS ${OMK_VITAGL_LIBS})
endif()
if(OMK_VITA_GAME)
  add_executable(omk_vita ${OMK_VITA_COMMON}
    ${CMAKE_CURRENT_SOURCE_DIR}/vita_main.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/ime.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/avmovie.cpp
    ${OMK_GL_TOOLS_SRC}
    ${ENGINE}/backends/sdl/play.cpp
    ${ENGINE}/backends/sdl/sdlfront.cpp
    ${ENGINE}/backends/sdl/playscene.cpp
    ${ENGINE}/backends/sdl/playstate.cpp
    ${ENGINE}/backends/sdl/playomkoptions.cpp   # OMK's own options pages (todo/graphics-menu.md)
    ${OMK_REMASTER_SRC}   # the remaster's frontend (OMK_REMASTER, above)
    ${OMK_GPU_SRC}
    ${OMK_HARNESS_SRC}
    ${ENGINE}/backends/sdl/playvr_off.cpp   # the VR seam's empty stubs (no OMK_VR here)
    ${ENGINE}/backends/sdl/playsetup_options.cpp
    ${ENGINE}/backends/sdl/playsetup_boot.cpp
    ${ENGINE}/backends/sdl/playsetup_session.cpp
    ${ENGINE}/backends/sdl/playsetup_adventure.cpp
    ${ENGINE}/backends/sdl/playsetup_devices.cpp
    ${ENGINE}/backends/sdl/playsetup_bodies.cpp
    ${ENGINE}/backends/sdl/playsetup_play.cpp
    ${ENGINE}/backends/sdl/playsetup_splash.cpp
    ${ENGINE}/backends/sdl/playsetup_finish.cpp
    ${ENGINE}/backends/sdl/playframe.cpp
    ${ENGINE}/backends/sdl/playframe_input.cpp
    ${ENGINE}/backends/sdl/playframe_input_parts.cpp
    ${ENGINE}/backends/sdl/playframe_control.cpp
    ${ENGINE}/backends/sdl/playframe_control_parts.cpp
    ${ENGINE}/backends/sdl/playframe_control_adventure.cpp
    ${ENGINE}/backends/sdl/playframe_modes.cpp
    ${ENGINE}/backends/sdl/playframe_modes_parts.cpp
    ${ENGINE}/backends/sdl/playframe_world.cpp
    ${ENGINE}/backends/sdl/playframe_world_scene.cpp
    ${ENGINE}/backends/sdl/playframe_world_staged.cpp
    ${ENGINE}/backends/sdl/playframe_world_staged_shoot.cpp
    ${ENGINE}/backends/sdl/playframe_world_crowd.cpp
    ${ENGINE}/backends/sdl/playframe_world_draw.cpp
    ${ENGINE}/backends/sdl/playframe_world_weather.cpp
    ${ENGINE}/backends/sdl/playframe_screens.cpp
    ${ENGINE}/backends/sdl/playframe_screens_rows.cpp
    ${ENGINE}/backends/sdl/playframe_screens_huds.cpp
    ${ENGINE}/backends/sdl/playframe_present.cpp
    ${ENGINE}/backends/sdl/playbench.cpp)
  set_source_files_properties(${ENGINE}/backends/sdl/play.cpp
    PROPERTIES COMPILE_DEFINITIONS "main=omk_play_main")
  if(OMK_VITA_GXM)
    target_compile_definitions(omk_vita PRIVATE OMK_VITA_GXM=1 OMK_BUILD_TAG="${OMK_VITA_TAG}")
  else()
    target_compile_definitions(omk_vita PRIVATE OMK_GLES=1 OMK_BUILD_TAG="${OMK_VITA_TAG}" OMK_VITA_GL_RELAY=1)
  endif()
  target_include_directories(omk_vita PRIVATE $ENV{VITASDK}/arm-vita-eabi/include/SDL2)
  # ...its calls, by name from the list the wrappers are made of
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/glcount_list.inl)
  file(STRINGS ${CMAKE_CURRENT_SOURCE_DIR}/glcount_list.inl OMK_COUNTED_LINES REGEX "^OMK_COUNTED")
  if(OMK_VITA_GXM)   # no GL to count or relay
    set(OMK_COUNTED_LINES)
  endif()
  foreach(line IN LISTS OMK_COUNTED_LINES)
    if(line MATCHES "^OMK_COUNTED\\([A-Za-z]+, [^,]+, ([A-Za-z0-9_]+),")
      target_link_options(omk_vita PRIVATE -Wl,--wrap=${CMAKE_MATCH_1})
    else()
      message(FATAL_ERROR "glcount_list.inl: no name read in: ${line}")
    endif()
  endforeach()
  # ...and THE RENDER THREAD's (`glrelay_vita.cpp`, `OMK_GL_RELAY=1`): every GL
  # name OMK's objects and SDL's call - a superset of the counter's GL names
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/glrelay_list.inl)
  file(STRINGS ${CMAKE_CURRENT_SOURCE_DIR}/glrelay_list.inl OMK_RELAY_LINES REGEX "^OMK_RELAY")
  if(OMK_VITA_GXM)
    set(OMK_RELAY_LINES)
  endif()
  foreach(line IN LISTS OMK_RELAY_LINES)
    if(line MATCHES "^OMK_RELAY\\([A-Z], [^,]+, ([A-Za-z0-9_]+),")
      target_link_options(omk_vita PRIVATE -Wl,--wrap=${CMAKE_MATCH_1})
    else()
      message(FATAL_ERROR "glrelay_list.inl: no name read in: ${line}")
    endif()
  endforeach()
  if(OMK_VITA_TUNE)   # real objects, as printf_c99.cpp above
    set_source_files_properties(${CMAKE_CURRENT_SOURCE_DIR}/glcount_vita.cpp ${CMAKE_CURRENT_SOURCE_DIR}/glrelay_vita.cpp
                                PROPERTIES COMPILE_OPTIONS "-fno-lto")
  endif()
  target_link_libraries(omk_vita omk_engine SDL2 ${OMK_GAME_LIBS}
    SceAudio_stub SceAudioIn_stub SceTouch_stub SceHid_stub SceMotion_stub SceRtc_stub SceAvPlayer_stub
    SceIofilemgr_stub pthread)
  vita_create_self(eboot.bin omk_vita UNSAFE)
  file(GLOB OMK_TABLES RELATIVE ${ENGINE}/../tables ${ENGINE}/../tables/*.json)
  set(OMK_TABLE_FILES)
  foreach(t ${OMK_TABLES})
    list(APPEND OMK_TABLE_FILES FILE ${ENGINE}/../tables/${t} tables/${t})
  endforeach()
  # THE PRECOMPILED SHADERS: vitaGL's shader cache as one Vita3K run wrote it
  # (`scripts/vita-shader-cache.sh`), carried as `app0:shader_cache/` and
  # copied into vitaGL's folder at start (`vita_main.cpp`). With none the
  # game still runs, on a console that has `libshacccg.suprx`.
  file(GLOB_RECURSE OMK_GXP RELATIVE ${CMAKE_CURRENT_SOURCE_DIR}/shader_cache
       ${CMAKE_CURRENT_SOURCE_DIR}/shader_cache/*.gxp)
  set(OMK_GXP_FILES)
  foreach(g ${OMK_GXP})
    list(APPEND OMK_GXP_FILES FILE ${CMAKE_CURRENT_SOURCE_DIR}/shader_cache/${g} shader_cache/${g})
  endforeach()
  list(LENGTH OMK_GXP OMK_GXP_COUNT)
  message(STATUS "precompiled shaders: ${OMK_GXP_COUNT} .gxp in the VPK")
  vita_create_vpk(omk_vita.vpk ${OMK_TITLE_GAME} eboot.bin
    VERSION ${VITA_VERSION} NAME ${VITA_APP_NAME}
    FILE ${ENGINE}/../traces/save-appart.bin bench/save-appart.bin   # the bench plan's player record
    ${OMK_TABLE_FILES} ${OMK_GXP_FILES})
endif()
