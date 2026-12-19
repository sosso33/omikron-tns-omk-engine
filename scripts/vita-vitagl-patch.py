#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""OMK's two patches to the pinned vitaGL.

    vita-vitagl-patch.py source/custom_shaders.c [source/vgl.c [source/utils/gpu_utils.c]]

1. A CACHED SHADER NEEDS NO COMPILER (custom_shaders.c).

vitaGL's HAVE_SHADER_CACHE keeps each compiled shader as `<xxh3 of the
source>.gxp`, but `glCompileShader` starts Sony's runtime compiler
(`libshacccg.suprx`, which only comes extracted from a console) BEFORE it looks
in the cache, and gives up when it is missing - so a full cache still needed
the compiler. Patched: the start is not fatal, and only a cache MISS with no
compiler refuses, in `glCompileShader` and in `glLinkProgram`'s postponed
compile.

3. A SHADER THAT DOES NOT COMPILE IS NOT CACHED (custom_shaders.c). With the
cache on, `compile_shader` serialises the program it just compiled - also
when the compile FAILED and the program is null, which reads address 0 and
kills the game (the console, 2026-12-19: a remaster variant refused by the
compiler, a data abort in `serialize_shader`). Patched: only a compiled
program is written; the failure then reaches `glLinkProgram` and the game's
own log. (Not HAVE_SHARK_LOG for the compiler's message: its callback
formats into a 1 KB stack buffer, and the build with it crashed in the next
console run; the game installs a log callback of its own instead.)

4. A BROKEN CACHE FILE IS A MISS, NOT A CRASH (custom_shaders.c). The crash
of 3. died IN the cache write - `sceIoOpen(..., O_TRUNC)` done, nothing
written - and left an EMPTY `.gxp`: every later launch read it as a program,
asked memory for a size out of its garbage and died in `unserialize_shader`
(three console runs, 2026-12-19). Patched: a cached file under 64 bytes is
removed and compiled again (`omk_open_cached`), and a new one is written to
`.tmp` and renamed, so a write cut short leaves nothing.

5. A STAGE THAT DID NOT COMPILE LEAVES THE PROGRAM UNLINKED (custom_shaders.c).
`glLinkProgram` went on after its postponed compile whatever came of it, and
read the fragment program's parameters from a null program (the console,
2026-12-19, once 3. and 4. let it get that far). Patched: it returns there,
the program not linked - `GL_LINK_STATUS` 0, which the game reads.

6. A COMPRESSED TEXTURE'S MIP LEVELS NEVER RACE ITS OWN UPLOAD
(utils/gpu_utils.c). A compressed level is swizzled into the texture by
`sceGxmTransferCopy` - QUEUED to the GPU, no sync - and the next level REALLOCS
the texture's memory (a CPU copy, the old block freed): the copy took level 0
before the transfer had written it, and the freed block went on receiving it
under another texture. The console showed WRONG TEXTURES in the remaster,
whose pack hands each texture its whole chain, and none with
`OMK_GLES_PACK_MIPS=0` (the reader, 2026-12-19). Patched: the transfers
finished (`sceGxmTransferFinish`) before a level grows the memory. NOT THE
CAUSE, it turned out (the reader still saw the STREET's textures in a
restaurant loaded from a save - textures not loaded there at all: memory
they had held, read through the lower levels), nor was the circular pool
(a finish after every level, tried and taken out). The game leaves the pack's
chain out on the Vita (`OMK_GLES_PACK_MIPS`); this guard stays, cheap.

2. MEMORY LEFT FOR THE FILM DECODER (vgl.c). SDL's GL context calls
`vglInitExtended`, which passes a CDRAM and a PHYCONT threshold of 0 - vitaGL
takes EVERY byte of both at start-up. The console's log then says `free: main
11264 KB, CDRAM 0 KB, PHYCONT 0 KB` when the films open, and SceAvPlayer, whose
hardware decoder needs memory of its own beyond the frame buffers it asks the
game for, STOPS three times and never gets READY (todo/handoff-vita-port.md
3b). Patched: `vglInitExtended` leaves 16 MB of each to the system.

Every anchor is asserted; run by scripts/vita-vitagl.sh on a fresh checkout of
the pinned commit.
"""
import sys


def patch_memory(path):
    s = open(path).read()
    if "OMK: memory left for the film decoder" in s:
        return
    a = """	return vglInitWithCustomThreshold(pool_size, width, height, ram_threshold, 0, 0, SCE_KERNEL_MAX_MAIN_CDIALOG_MEM_SIZE, msaa);
"""
    assert s.count(a) == 1, "vglInitExtended's thresholds moved"
    s = s.replace(a, """	// OMK: memory left for the film decoder - 16 MB of CDRAM and of PHYCONT
	return vglInitWithCustomThreshold(pool_size, width, height, ram_threshold, 16 * 1024 * 1024, 16 * 1024 * 1024, SCE_KERNEL_MAX_MAIN_CDIALOG_MEM_SIZE, msaa);
""")
    open(path, "w").write(s)
    print("patched", path)


def patch_mips(path):
    s = open(path).read()
    if "OMK: the transfers finished" in s:
        return
    a = """		if (mip_count >= mip_level)
			texture_data = tex->data;
		else {
			texture_data = vgl_realloc(tex->data, tex_size);"""
    assert s.count(a) == 1, "gpu_alloc_compressed_texture's mip realloc moved"
    s = s.replace(a, """		if (mip_count >= mip_level)
			texture_data = tex->data;
		else {
			sceGxmTransferFinish(); // OMK: the transfers finished - the earlier levels' swizzles are queued
			texture_data = vgl_realloc(tex->data, tex_size);""")
    open(path, "w").write(s)
    print("patched", path)


if len(sys.argv) > 3:
    patch_mips(sys.argv[3])
if len(sys.argv) > 2:
    patch_memory(sys.argv[2])

path = sys.argv[1]
s = open(path).read()
if "OMK: a cached shader needs no compiler" in s:
    sys.exit(0)

a = """	if (!is_shark_online && !start_shader_compiler()) {
		SET_GL_ERROR(GL_INVALID_OPERATION)
	}
	
	// Grabbing passed shader
	shader *s = &shaders[handle - 1];
"""
assert s.count(a) == 1, "glCompileShader's compiler start moved"
s = s.replace(a, """	// OMK: a cached shader needs no compiler - the start is not fatal, a MISS is
	if (!is_shark_online)
		start_shader_compiler();
	
	// Grabbing passed shader
	shader *s = &shaders[handle - 1];
""")

b = """	if (s->is_glsl) {
		glsl_translator_process(s);
	}
	vgl_compile_shader(s, GL_FALSE);
}
"""
assert s.count(b) == 1, "glCompileShader's compile tail moved"
s = s.replace(b, """	if (!is_shark_online) { // OMK: a miss, and nothing to compile it with
		SET_GL_ERROR(GL_INVALID_OPERATION)
	}
	if (s->is_glsl) {
		glsl_translator_process(s);
	}
	vgl_compile_shader(s, GL_FALSE);
}
""")

c = """		if (!p->vshader->prog || !p->fshader->prog) {
			if (p->vshader->is_glsl || p->fshader->is_glsl) {
				glsl_translator_set_process(p->vshader, p->fshader);
			}
"""
assert s.count(c) == 1, "glLinkProgram's postponed compile moved"
s = s.replace(c, """		if (!p->vshader->prog || !p->fshader->prog) {
			if (!is_shark_online && !start_shader_compiler()) { // OMK: a miss, no compiler
				glsl_sema_mode = VGL_MODE_POSTPONED;
				SET_GL_ERROR(GL_INVALID_OPERATION)
			}
			if (p->vshader->is_glsl || p->fshader->is_glsl) {
				glsl_translator_set_process(p->vshader, p->fshader);
			}
""")
d = """#ifdef HAVE_SHADER_CACHE
	SceUID f = sceIoOpen(cache_fname, SCE_O_CREAT | SCE_O_WRONLY | SCE_O_TRUNC, 0777);
	size_t sz;
	void *buf = serialize_shader(NULL, &sz, s, save_bindings);
	sceIoWrite(f, buf, sz);
	sceIoClose(f);
	vgl_free(buf);
#endif
"""
assert s.count(d) == 1, "compile_shader's cache write moved"
s = s.replace(d, """#ifdef HAVE_SHADER_CACHE
	if (s->prog) { // OMK: a shader that did not compile is not cached
		SceUID f = sceIoOpen(cache_fname, SCE_O_CREAT | SCE_O_WRONLY | SCE_O_TRUNC, 0777);
		size_t sz;
		void *buf = serialize_shader(NULL, &sz, s, save_bindings);
		sceIoWrite(f, buf, sz);
		sceIoClose(f);
		vgl_free(buf);
	}
#endif
""")
e = """	if (p->status == PROG_LINKED) {
		vgl_log("%s:%d: %s: A program has been re-linked."""
assert s.count(e) == 1, "glLinkProgram's re-link test moved"
s = s.replace(e, """	if (!p->vshader->prog || !p->fshader->prog) { // OMK: a stage did not compile - not linked
		return;
	}
""" + e)
for name in ("vert_fname", "frag_fname"):
    old = "SceUID f = sceIoOpen(%s, SCE_O_RDONLY, 0777);" % name
    assert s.count(old) == 1, "glLinkProgram's cache read of %s moved" % name
    s = s.replace(old, "SceUID f = omk_open_cached(%s); // OMK" % name)
old = "\tSceUID f = sceIoOpen(fname, SCE_O_RDONLY, 0777);\n\tif (f >= 0) {\n\t\tvgl_free(s->source);"
assert s.count(old) == 1, "glCompileShader's cache read moved"
s = s.replace(old, "\tSceUID f = omk_open_cached(fname); // OMK\n\tif (f >= 0) {\n\t\tvgl_free(s->source);")
old = """		SceUID f = sceIoOpen(cache_fname, SCE_O_CREAT | SCE_O_WRONLY | SCE_O_TRUNC, 0777);
		size_t sz;
		void *buf = serialize_shader(NULL, &sz, s, save_bindings);
		sceIoWrite(f, buf, sz);
		sceIoClose(f);
		vgl_free(buf);
"""
assert s.count(old) == 1, "the cache write (patch 3) moved"
s = s.replace(old, """		char tmp_fname[272]; // OMK: written whole, then renamed
		sprintf(tmp_fname, "%s.tmp", cache_fname);
		SceUID f = sceIoOpen(tmp_fname, SCE_O_CREAT | SCE_O_WRONLY | SCE_O_TRUNC, 0777);
		size_t sz;
		void *buf = serialize_shader(NULL, &sz, s, save_bindings);
		int wrote = sceIoWrite(f, buf, sz);
		sceIoClose(f);
		vgl_free(buf);
		sceIoRemove(cache_fname);
		if (wrote == (int)sz)
			sceIoRename(tmp_fname, cache_fname);
		else
			sceIoRemove(tmp_fname);
""")
anchor = "static program progs[MAX_CUSTOM_PROGRAMS];\n"
assert s.count(anchor) == 1, "the shader file's statics moved"
s = s.replace(anchor, anchor + """#ifdef HAVE_SHADER_CACHE
// OMK: a cached program that cannot be one (a write cut short) is a miss
static SceUID omk_open_cached(const char *fname) {
	SceUID f = sceIoOpen(fname, SCE_O_RDONLY, 0777);
	if (f < 0)
		return f;
	if (sceIoLseek(f, 0, SCE_SEEK_END) < 64) {
		sceIoClose(f);
		sceIoRemove(fname);
		return -1;
	}
	sceIoLseek(f, 0, SCE_SEEK_SET);
	return f;
}
#endif
""")
open(path, "w").write(s)
print("patched", path)
