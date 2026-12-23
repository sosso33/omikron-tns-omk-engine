# The game state — what the game remembers

Start at [`../CLAUDE.md`](../CLAUDE.md) for the working practice these findings
depend on, and [`RECONSTRUCTION.md`](RECONSTRUCTION.md) for where this sits in
the plan: it is **phase 6 stage 2**, the schema everything else in the
simulator is written against.

The question this answers is narrow and it decides the shape of a replica:
*which bytes carry the game forward?* Not what is on screen, not what is
loaded — what survives an area change, a reincarnation and a save.

The answer is one allocation.

```c
sub_408E00 (0x00408E00):  Mem_Calloc(0x2000, 1)    /* 8192 bytes, once */
```

Everything else — the resident area and scene blocks, the 100 actor records,
the script contexts, the loaded meshes — is rebuilt from the archives on
demand. Two globals sit beside the block and are saved with it (the clock,
§6). Nothing else is persistent.

---

## 1. Where the block comes from

```
IAM\START ────► the 8192-byte game DB ────► State_Apply ────► playing
   5686 bytes       g_GameDB (0x4E6D94)      0x0040DB00

IAM\GAMES slot ──►      the same 8192      ──►     ditto
```

`Game_NewGame` (0x0040E060) allocates the block zeroed, copies `IAM\START` over
the front of it, and hands it to `State_Apply`. `Game_LoadSave` (0x00408FC0)
does exactly the same with a save slot's copy. **`IAM\START` is not a container
and not a script file** — it is the new-game save, byte for byte the same
structure a save slot holds. (The earlier reading of it as a script archive is
the third row of `CLAUDE.md` §1's table.)

The file is 5686 bytes and the live block 8192: everything past the file is
zero and stays zero. The save writes all 8192 back.

## 2. The layout

Offsets are from the start of the block. The walk below is
`tools/gamestate.py --raw`, and it **lands exactly on the file size**.

```
   +0    u32    version                      103
   +4    u32    stamp                        19991004 - the build date
   +8    i32 x6 offsets of the six arrays    file-relative; State_Apply
                                             turns them into pointers
   +32   u16 x6 their entry counts           694 259 670 1032 791 4558
   +44   i32 x3 the player's position        x, y, z  (raw units, §5)
   +56   i32    the player's facing          0..4095
   +60   ...    the player's character record  276 bytes - §4
   +336  char[256]  bio string 0             what the record's +0 points at
   +592  char[256]  bio string 1             ... and its +4
   +848  i16 x18    object list 0            what the player is carrying
   +884  i16 x256   object list 1            the second list - §3
   +1396 i16 x9     object list 2            the memo journal
   +1414 i16    the current area
   +1416 i16    the current scene            -1 for none
   +1418        (2 bytes of alignment)
   +1420 i32 x694    the variables           VARIABLES.TAG names them
   +4196 i16 x259    scene resident per area
   +4716 2 bits x670   prop state
   +4884 1 bit x1032   character/object shown
   +5016 1 bit x791    address enabled
   +5116 1 bit x4558   zone state
   =5686 end of file
```

Every one of the fixed offsets is `State_Apply`'s own arithmetic, read out of
`Runtime.exe.asm` rather than inferred:

```asm
lea     ecx, [eax+3Ch]      ; dword_69BC6C = the player's record, +60
lea     edx, [eax+150h]     ; and its two bio pointers, +336 ...
mov     [ecx], edx
lea     edx, [eax+250h]     ; ... and +592
mov     [ecx+4], edx
add     eax, 350h           ; Src        = object list 0, +848
add     eax, 24h            ; +36  = 18 x i16
mov     dword_69BD70, eax   ;            list 1, +884
add     eax, 200h           ; +512 = 256 x i16
mov     dword_69BD7C, eax   ;            list 2, +1396
push    12h  / 100h / 9     ; the three capacities: 18, 256, 9
movsx   edx, word [eax+586h]  ; +1414 the area
movsx   ecx, word [eax+588h]  ; +1416 the scene
lea     ebp, [ecx+2Ch]        ; +44   the position
```

### The six arrays, and how they are checked

Their offsets are stored; their **lengths** are not read by the runtime at all,
so the six `u16` counts at `+32` are a data-side identification. What makes it
safe is that all six agree with numbers established elsewhere, from six
independent sources, and that the arrays then tile the file with no slack:

| # | ptr | count | entry | count | corroborated by | span |
|---|---|---|---|---|---|---|
| 0 | +8 | +32 | i32 | 694 | `VARIABLES.TAG`'s highest index is **693** | 2776 |
| 1 | +12 | +34 | i16 | 259 | `AREAS.TAG`'s highest index is **258** | 518 |
| 2 | +16 | +36 | 2 bits | 670 | the prop table's **670** dense state indices | 168 |
| 3 | +20 | +38 | 1 bit | 1032 | the object table's **830 AREA + 202 SCENE** records | 129 |
| 4 | +24 | +40 | 1 bit | 791 | `ADDRESSES.TAG` holds **791** entries | 99 |
| 5 | +28 | +42 | 1 bit | 4558 | the **4558** trigger zones | 570 |

Each array starts on a 4-byte boundary, so the spans plus 8 bytes of padding
reach 5686 = the file size. And a second, sharper test the data could fail:
**no bit is set past a declared count**. If array 5 were really longer than
4558 zones, or array 4 shorter than 791 addresses, the two spare bits in the
last byte of one of them would have to carry something; 0 of the 3 spare bits
across the three one-bit maps is set. `verify.py: game state`.

### The accessors, which is what fixes each array's meaning

Not one of these is guessed from the contents:

| array | function | what it does |
|---|---|---|
| variables | `Var_Get` / `Var_Set` 0x0040E510 | `u32(ptr + 4 * i)` — about twenty VM opcodes |
| scene per area | `Area_GetLoadedScene` 0x0040B140 | `i16(ptr + 2 * area)`; `scene.load` / `scene.unload` write it |
| prop state | `ObjectState_Get` / `_Set` 0x0040B010 | `(byte[i/4] >> 2*(i%4)) & 3` |
| object shown | `State_SetBit` 0x0040AF30 | one bit; `Scene_LoadProps` replays `object.show` from it |
| address enabled | `Address_SetEnabled` 0x0040B090 | one bit; VM ops 87/88 `address.enable`/`.disable` |
| zone state | `Zone_StateBit` 0x0040D500 | one bit, index masked `& 0x7FFF` |

**`ObjectState_Get` sign-extends.** The byte is loaded `movsx`, the mask
`3 << 2*(i % 4)` is built in a byte register and sign-extended as well (0xC0 at
`i % 4 == 3`), and the result is `sar`'d — so for indices ≡ 3 (mod 4) state 3
reads back as **−1** and state 2 as **−2**. Nothing in the game can see it: op
68, op 76 and `Scene_LoadProps` all mask the low byte (`test al, 1`,
`or al, 2`). It is recorded because a replica that "corrects" it and a replica
that keeps it are indistinguishable until something compares the value rather
than masking it.

### Which VM opcode writes which array

**read from the handlers**, 2026-09-02: every handler block in
`clean/_vmhandlers.json` scanned for a call to each accessor above, with op 120
read from the raw assembly because its block is the function after its handler.
Counts are over the 5785 world-script slots (`IAM\AREA` + `IAM\SCENE` +
`IAM\GLOBAL`), the convention the rest of `docs/` uses — see SCRIPT_VM's note
on site counts, because the review in `todo/iam-script-engine.md` counts a
smaller corpus and quotes lower figures.

| array | opcodes that write it | sites |
|---|---|---|
| **variables** `+1420` | 12 `set.var` · 13 `set.var2` · 14 `set.var.i8` · 15 `set.var.i16` · 16 `set.var.i32` · 17 `set.var.var` · 18 `set.var.pop` · 19 `var.add` · 20 `var.sub` · 21 `var.mul` · 22 `var.div` · 23 `var.and` · 24 `var.or` | 713 · 705 · 217 · 9 · **0** · 150 · 73 · 354 · 403 · **0** · 74 · **0** · **0** |
| | 49 `var.set.has_object` · 75 `var.set.used_object` (both through `Script_StoreVar` 0x00401AE0) | 222 · 235 |
| | 86 `var.set.actor_stat` · 91 `var.set.player_id` · 115 `var.set.timer` · 120 `var.set.random` · 128 `inventory.transfer` | 459 · 63 · 5 · 255 · 3 |
| **scene per area** `+4196` | 71 `scene.load` · 72 `scene.unload` (`Area_SetLoadedScene`) | 78 · 82 |
| **prop state** `+4716` | 68 `object.release` · 76 `object.show` · 77 `object.hide` (`ObjectState_Set`) | 226 · 249 · 183 |
| **object shown** `+4884` | 78 `character.show` · 79 `character.hide` (`State_SetBit`) | 1256 · 1980 |
| **address enabled** `+5016` | 87 `address.enable` · 88 `address.disable` (`Address_SetEnabled`) | 41 · 22 |
| **zone state** `+5116` | 64 `zone.enable` · 65 `zone.disable` (`Zone_SetStateBit`, each followed by `Zones_RegisterAll`) | 1510 · 1969 |
| **object lists** `+848/+884/+1396` | 50 `inventory.add` · 51 `inventory.remove` · 52 `inventory.remove_all` (49 reads them) | 472 · 78 · 210 |

Four things the table is worth reading for:

* **op 93 `actor.stat.set` is not here.** It reads a variable (`Var_Get`) and
  writes an *actor record*, which is not in the block — except for the player,
  whose 276-byte record is (§4). Its 781 sites are the largest stat channel in
  the game and every one of them lands outside the saved arrays unless the
  target is the player.
* **The `ObjectShown` bit index is the character record's `+18`**, not the
  object id: ops 78/79 resolve the actor with `Scene_FindObjectRecord` - on the
  RUNNING CONTEXT'S area slot (`ctx+0x1F`) - read `movsx eax, [esi+12h]` and
  hand that to `State_SetBit`. An id two areas both place has TWO records and
  two bits (Anekbah's street and restaurant: actor 59's are 2 and 163), and
  the script's own area decides which is written (`docs/SCRIPT_VM.md`, "Naming the opcodes", the
  note after op 79; `todo/drift-audit.md` M4). `character.hide -1`
  writes **no** bit at all — it is `sub_41CED0(Actor_Player(), 1)`, hiding the
  player.
* **Five of these opcodes are the only writers of their array**, so a replica
  that stubs them leaves the array at whatever `IAM\START` shipped: the prop
  state, the shown bitmap, the address bitmap and the object lists have no
  other script-side route in.
* The scene-per-area entry is what makes `scene.load` survive a save: the DB
  names the scene, and the next load of that area brings it back.

Port status as of 2026-09-02: the variable writers 12–24 and the zone,
address and scene-of-area arrays are ported; 49, 75, 86, 91, 93, 115, 120, 128
and the prop/shown/object-list writers are the subject of
`todo/iam-script-engine.md` 22, 24, 28, 29, 30, 33 and 35 — 78/79's bit and
120 landed with this batch.

## 3. The object lists

`State_Apply` points three of the four lists into the block and gives them
their capacities; the fourth is a scratch list. The list is a plain array of
`OBJECTS` ids terminated by `-1`, and `ObjectList_SetCapacity` recovers the
count by scanning for that terminator — which is why the count is not stored.

| list | slots | where | what it is |
|---|---|---|---|
| 0 | 18 | +848 | **carried inventory.** `Game_HandleEvent` case 10 — picking a prop up off the floor — inserts here, and only here |
| 1 | 256 | +884 | a second list the inventory screen moves items into (case 36 action 7) and back out of (action 8); objects of kind 1, the hand weapons, are refused |
| 2 | 9 | +1396 | **the memo journal.** All **78** `inventory.add` sites naming it name an object called `Memo NNN …`, and nothing else is ever added. **THREE ROUTES fill it** (2026-09-16, after a reader asked which): **76** sites in the world scripts (`IAM\AREA` + `IAM\SCENE` + `IAM\GLOBAL`), **7** more in DIALOGUE ACTION scripts - a conversation's `ptr[4..7]`, 6 conversations, which is memos "heard in dialog" - and, through GLOBAL's **message-4** handler at offset 168, EXAMINING a document: the handler tests the examined object against ids (89 *Note dossiers archives*, 97 *Note Anissa* - both document kinds), plays `ZVO P315 DATA MEMORIZED` and adds the memo. So reading a document in the sneak unlocks memos as surely as talking does |
| 3 | 16 | — | **the shop stock**, rebuilt from the resident area's own object array (`AREA +8`) whenever a shop screen opens. Not stored |

`verify.py: object lists` holds the memo test and the starting inventory.

### What the four opcodes do to a list

The list is a plain array with a terminator and no stored count, so every
operation has to leave that recoverable. All four are transcribed in
`engine/src/script/gamestate.cpp`; `verify.py: engine game state` runs them.

| op | function | what it does |
|---|---|---|
| 49 `var.set.has_object` | 0x0040A440 | scans the first `count` entries of the list in **field 0** for the object in **field 1**, and writes 1 or 0 into the variable in field 2 |
| 50 `inventory.add` | 0x0040A4D0 → `Inventory_Insert` 0x004098E0 → `ObjectList_InsertFront` 0x00409CB0 | inserts at the **front**, refusing a full list |
| 51 `inventory.remove` | 0x0040A5A0 | removes one copy, shifting the tail down and writing `0xFFFF` into the **last** slot |
| 52 `inventory.remove_all` | 0x0040A6A0 | the same removal repeated until the id is gone |

**The insert is at the FRONT, not the end.** `ObjectList_InsertFront` is
`memmove(base + 2, base, 2 * capacity - 2)` and then `base[0] = id`, so the
newest item is index 0 and the terminator slides up one slot; dropping the last
slot is safe because the function's first line is
`if (capacity == count) return 0`. An append is self-consistent — it keeps the
terminator scan true and every count right — and it puts the wrong item under
the inventory screen's cursor, which is the shape of error CLAUDE.md §1 warns
about.

**The duplicate refusal belongs to the list, not to the opcode.** The 50
handler scans for the id first only when its list selector is 2 or 3
(`cmp edi, 3 / cmp edi, 2`), so the memo journal and the shop stock cannot hold
two of anything and the two carried lists can.

Each list also has a **parallel 56-byte record array** (`dword_69BD68`, copied
out of `IAM\OBJECT` on insert) that the removals shift in step. It is a runtime
cache, not state: it is not in the DB, it is not saved, and a replica rebuilds
what it holds from the object table by id.

No script has reached any of this yet — the four opcodes are stubs in the port
(`todo/iam-script-engine.md` 29); the accessors under them landed 2026-09-02.

List 1 has no name in the code, and it is the one thing here worth being
careful about. What is established:

* the inventory screen moves an item from list 0 into it and back by hand —
  `Game_HandleEvent` case 36, actions 7 and 8 — refusing kind 1, the hand
  weapons, and refusing either direction when the destination is full;
* **no script ever adds to it.** `inventory.add` runs at 472 sites — 369 on
  list 0, 78 on list 2, 25 on the shop — and **0** on list 1;
* the three `inventory.transfer` sites in the game are all in
  `2-32 Prison Pamoka` — 0→1 twice on the way in, 1→0 on the way out. The
  prison confiscates what you are carrying into exactly this list;
* the scripts read it 27 times with `var.set.has_object`, always about a plot
  item (`Carte de Police Kay'l`, `Dossier Jenna`, `Bombes Tetra`, `Sort
  Désincarnation`), and 9 of the 10 sites in the whole corpus that store into
  a variable called `Inventaire 2` are reading it. That is the data's own name
  for it, offered as such and not as a finding.

A second carried list, then, at fourteen times the size — but what the fiction
calls it is not established, so it is left as "list 1".

The new game's lists are §7.

**`inventory.remove_all list, −1` does nothing, and that is the engine's.** Its
`id == −1` arm (`loc_40A7D8`; 37 shipped sites, every one `0, −1` — the
reincarnation clean-out, since the flag it tests is the OBJECT record's "lost on
reincarnation" bit copied into the cache at `+0x24`) finds the entry to remove
with `cmp word ptr [ecx], 0FFFFh` over the first `count` ids: the compiler folded
the opcode's own operand into the inlined find, so it looks for the terminator
inside the counted run and never reaches the removal. `GameState::listRemoveAll
(list, −1)` returns 0 from the other side, so the port and the game agree — by
two different routes. `verify.py: engine world ops`, `remove_all.minus1.count`.

**`inventory.transfer` (128, 0x405810)** moves the first *n* ids of one list to
the FRONT of another, one `ObjectList_InsertFront` + `ObjectList_RemoveAt(from, 0)`
at a time — so they arrive reversed — with *n* from a variable (−1 = all), clamped to
the source's count and the destination's free room, and written back to a second
variable unless that is −1; a negative *n* moves nothing and is stored as it is.
Its 3 sites are all SCENE 7, between lists 0 and 1, variable 270 on both ends.

**Port status (2026-09-02):** 49, 50, 51, 52 and 128 execute in `engine/`
(`Interpreter`, behind `setWorldWrites`). **Since 2026-11-07 with
`Inventory_Insert`'s kind gate** (`Session::insertObject`, reached by op 50
through `WorldHooks::insertObject`): 27 of the 473 `inventory.add` sites add
seteks and 14 add ammunition, which the engine folds into Argent or a carried
gun's count instead of a slot - and until then took a slot in the port.

**`Inventory_Insert` (0x004098E0), read whole.** Op 50, the take
(`Game_HandleEvent` case 10), the multiplan's withdrawal (case 8) and the
shop's purchase (case 38) all call `Inventory_Insert(rec, list, player)` and
insert a row only when it answers 1. On the object's kind (record `+2`), over
the rows of `list`:

| kind | answer |
|---|---|
| 12 seteks, 13 rings | `Object_ApplyEffect`, 0 - a count, no row |
| 7..11, a magazine | a gun of kind − 5 in the list: the effect (its rounds), 0; none: 1 - a row, kept for a later gun |
| 2..6, a gun | a gun of the same kind: the effect (a gun's quantity is 0), 0; none: every magazine of kind + 5 in the list applied and removed from it, then 1 |
| any other | 1 |

`Object_ApplyEffect` (0x00409780) adds a valuable record's `+12` quantity to
property 4 (12), 5 (13) or **35** - the ammunition, five int16 at record
`+260`, slot kind − 2 for a gun and kind − 7 for its magazine, read by slot
(`Actor_GetProperty`'s `+8` carries the slot in, the count out) and written
`(slot << 16) | (sum & 0xFFFF)`, the sum stopped at 0xFFFF by a signed test.
The shipped magazines give 50 (Double-Waver), 30 (Octogun), 20 (Decagun), 10
(Mégazooka) and 2 (Hypra) rounds. `verify.py: engine: inventory insert`.

## 4. The player's character record

`+60` is a **276-byte character record**, the same structure the `AREA +56` and
`SCENE +24` tables hold — see [FILE_FORMATS 5e](FILE_FORMATS.md). It is not a
copy of one; it *is* the player, and `Actor_FindById` (0x0040B190) says so by
returning `g_GameDB + 60` before it scans anything, whenever the id asked for
matches the id at `+272` of this record.

Two consequences:

* **Reincarnation is a memcpy.** VM opcode 56 `player.become` copies 268 bytes
  of the target's record to `+68` and the two bio strings into the buffers at
  `+336` / `+592`. Everything about "who you are" then persists, because it is
  inside the saved block. Read at the handler 2026-09-02: `strcpy` of the actor
  record's two bio pointers into `+336` and `+592`, then `rep movsd` of 0x43
  dwords from the record's `+8` into `+68` — everything but the two pointers
  `State_Apply` plants. So `+272` **is** the player's actor id: `IAM\START`
  ships it as −1 and AREA 118's startup script writes 136 (`KUM_FN`) before
  anything else. Ported 2026-09-02 (`todo/iam-script-engine.md` 32).
* **The two pointer fields are runtime-only.** `State_Apply` overwrites `+60`
  and `+64` (the record's own `+0` and `+4`) with pointers to the two bio
  buffers, and the serializer does not put them back — so those 8 bytes are
  dead in a save file and hold a stale address from the session that wrote it.
  They are `0xFFFFFFFF` in `IAM\START`. This is exactly the 8 bytes the round
  trip in §8 is allowed to differ at.

**And `+8` is the character's NAME.** Read out of the save file 2026-09-06,
where the player record's strings are plainly visible: `+8` is `KAY'L 669`,
`+40` is `Agent-Enquêteur`, `+72` is the `.CTL` (`H1AVNT`) and `+144` the
`.3DO` (`HO1_FN`) — the last two already documented from the other end. `+8`
matters beyond the record, because `SaveDir_Build` lifts exactly those 32
bytes into the save directory and the load panel draws them as the row label
(§8). Since reincarnation replaces the record, the name in a save is the body
the player was wearing when it was written, not "Kay'l" for ever.

Fields established here that FILE_FORMATS did not yet carry, all from
`Actor_GetProperty` (0x0040B360) and the inventory screen's item labeller:

```
+202  i16[4]  \
+210  i16[4]   |  six parallel 4-entry arrays, +202..+250. Property 0x15 looks
+218  i16[4]   |  an input value up in +226 and returns the matching +234;
+226  i16[4]   |  0x16 returns +242 instead; 0x22 returns +210<<16 | +218 and
+234  i16[4]   |  the matching +202. What they hold is not established.
+242  i16[4]  /
+250  i16[10]  ammunition, indexed by the GLOBAL weapon-table slot. Slots
               5..9 are the five guns: the inventory screen appends
               `u16(rec + 256 + 2*kind)` to a gun's label for kinds 2..6,
               which is this array at 5..9, and the fire path refuses when
               `i16(rec + 250 + 2*slot)` is 0.
+270  i16      the OBJECTS id being held, -1 for none
+272  i16      the character id
```

**Every script-side write to the player lands here, and needs no actor table.**
`Actor_FindById` returns this record before scanning a chunk whenever the id is
−1 or matches `+272`, so `actor.stat.set −1, …` (736 of 784 sites), `var.set.
actor_stat −1, …` (459 of 460), `var.set.player_id` (the `+272` itself) and the
held-object field at `+270` (DB `+330`, written by `object.hold.actor`, cleared by
both releases) are all edits to the saved block. `engine/`'s interpreter does them
on `GameState` directly; only another actor's record goes through `WorldHooks`.
And `Actor_SetProperty`'s clamps are unsigned (`cmp esi, 0C8h ; jbe`): a Vie
written as −5 reads back 200.

## 5. Position, facing, area — written once, by the serializer

`+44..+56` and `+1414`/`+1416` are **not live state**. Each is written at
exactly one site, `State_Save` (0x0040D950), and read at exactly one site,
`State_Apply`. During play the answer to "where am I" lives in the area-slot
globals (`dword_69BC48[4 * dword_69BC60]` and its scene twin) and in the
player's actor record; these fields are the snapshot taken when the game is
written out.

The two conversions, quoted exactly because a replica has to reproduce them:

```
save   raw = trunc(world * 0.0254 * 256)               flt_4BC050, flt_4BC054
                then +1 if that is closer, measured
                through raw * 0.15378937               flt_4BC058
load   world = raw * 100 * 0.00390625 * 0.3937007874015748 - 1.0
                                        dbl_4BC030  dbl_4BC038  dbl_4BC040

save   raw = int(degrees * 11.37777777777778) & 0xFFF     ( = 4096 / 360 )
load   degrees = raw * 0.087890625                        ( = 360 / 4096 )
```

**The save side is not `nearest_int`, and this paragraph said it was until
2026-09-06.** The assembly is `call _ftol` — MSVC's helper, which truncates
**towards zero** — followed by `lea edx, [ecx+1]` and one `fcompp`: the only
alternative it ever considers is `v+1`, never `v-1`. For a positive coordinate
those two straddle the true value and the comparison does pick the nearer, so
the paraphrase is right there. For a **negative** one both candidates lie on
the zero side of it, and the result can only ever be rounded *towards zero*.

Measured over every raw from −30000 to 30000 pushed back through the engine's
own inverse: **15113 of the 30000 negatives do not come back, 0 of the
positives do, and all 15113 land exactly one unit towards zero.** One unit is
0.154 world units, so the bias is small — and an order of magnitude smaller
than the whole unit the load side subtracts below. It is recorded because a
replica that writes the obvious `lround` here passes every other check in this
tree and is wrong on half the map; `verify.py: engine: save write` sweeps it.

The scale factors are inverses — `0.15378937 == 100/(256*2.54)` — but **the
load subtracts a whole world unit that the save never added**, so a position
round trip is not the identity: it moves the player `(-1, -1, -1)` per save and
reload. The `- 1.0` is not local to this path; `Global_Load` applies the same
`x * 100 / 256 / 2.54 - 1` to the world-camera coordinates, so it is the
engine's standard raw→world conversion and it is the *save* side that is
missing its half. Recorded as observed; nothing here says it was intended.

The facing pair is a true inverse to within rounding.

### 5a. Everything `State_Apply` does with these five fields

Re-read end to end on 2026-09-06, because the port had begun consuming them
and a field consumed on a partial reading is one that corrupts a save later.
In `State_Apply`'s own order:

```
u16(u32(g_GameDB, 12), 2 * i16(g_GameDB, 1414)) = u16(g_GameDB, 1416);
result = Area_Load(i16(g_GameDB, 1414), 0);
...
if (u16(g_PlayerRecord, 272) != 0xFFFF) {          <- THE GUARD
    ... the area's music, the actor slot, the model, then
    v21[0..2] = (double)(100 * raw) * 0.00390625 * 0.3937007874015748 - 1.0;
    v21[3]    = (double)facing * 0.087890625;
    Actor_SetPlacement(slot, v21);
    ... Actor_Attach, the .CTL bank list, Player_SetActor
}
```

**`+1416` is used twice, and the first use is the one that matters.** `+12` is
the scene-per-area table, so the header's scene is copied into that table for
the header's area *before* the area is loaded — and `Area_Load` opens with
`v35 = i16(u32(g_GameDB, 12), 2 * a1)` and ends
`if (v35 == -1) residentScene[slot] = -1; else Scene_Load(slot, v35)`. So the
**header decides which scene goes over the area a save resumes in**, and the
table is only how it gets there.

That the two can disagree is what makes the write meaningful: they have
different writers — the table is written by opcode 71 `scene.load`
(`Area_SetLoadedScene`), the header by `State_Save` out of the live resident
slot. In all **4** real save slots this repo holds they already agree, which
is why the port's omission of the copy never showed;
`verify.py: engine: save write` asserts the 4 so it stops being an assumption.

**The placement is gated on the player record's `+272`.** The entire spawn
half — model, bank list, `Player_SetActor` and the placement with them — sits
inside `if (u16(g_PlayerRecord, 272) != 0xFFFF)`. A block whose record names
no actor carries a placement that means nothing, and `IAM\START` is exactly
that block.

**The conversion is signed, and integer before it is float.** The assembly is
`lea eax,[eax+eax*4]` twice then `shl eax, 2` — a wrapping 32-bit multiply by
100 — and then `fild`, a **signed** load. (Hex-Rays types three of the four
operands unsigned and casts the fourth `(int)`; that is decompiler noise, all
four are `fild`.) No position a player can reach comes near the wrap — it
needs about 84 km — but the port reproduces it anyway, because the only place
it could ever show is a corrupt or hand-edited slot, which is the case worth
being right about.

**And the round trip is still not the identity**, for the reason §5 gives: the
`- 1.0` here has no counterpart on the save side.

## 6. The clock, and the Omikron calendar

Two globals, saved beside the block and restored with it:

| | | new game | |
|---|---|---|---|
| `dword_4C2BD4` | the day counter | **52** | `Game_NewGame` calls `sub_41E670(52)` |
| `dword_4C2BD0` | the time within the day | **2000000** | ... and `sub_41E750(2000000)` |

The two formatters at 0x0041E690 and 0x0041E6E0 spell the calendar out, and
every constant is a `dd` in the data segment:

```
41 days per month   (dword_4C2C14 = 29h)      13 months  (dword_4C2C18 = 0Dh)
year zero 7216      (a literal in the sprintf)
3600000 units per day (dword_4C2C0C)
   / 21 hours (4C2C1C)  / 15 minutes (4C2C20)  / 33 seconds (4C2C24)

Aqed  Nadim  Andar  Xenep  Nevod  Ganevat  Osmydep
Qomivo  Taznevet  Ustanevat  Nivat  Mozkanep  Primevat
```

So the new game begins on **12 Nadim 7216 at 11:10:00**, and time advances in
`sub_41E600` by 166 units per tick with the day rolling over on the divide.

**The shipped content confirms the calendar.** Eight objects in `IAM\OBJECT`
are in-world newspapers whose names carry a date — and all eight are legal
dates in this calendar: their month is one of the thirteen names and their day
never exceeds 41, with `Omikron News - 41 Andar 7216` sitting exactly on the
month length and `37 Aqed` ruling out anything shorter. The first of them,
**`Omikron News - 11 Nadim 7216`, is dated the day before the game starts** —
the paper in Kay'l's apartment on the morning of day 52. Nothing in the code
and nothing in the object table knows about the other; they agree anyway.
`verify.py: game clock`.

**The unit is a millisecond**, derived rather than assumed: `Clock_Tick`
(0x0041E600) adds **166** units per 5 frame units — a sixth of a second at
30 fps, so 996 units a real second — `Timer_Format` divides by 1000 to get
seconds, and VM op 113 multiplies its operand by 1000. A day is 3600000 units,
which is 3600 seconds, an hour of real time.

## The script timer

*(Unnumbered on purpose: the sections after this one are cited by number.)*

Five opcodes and one read, over three globals — `g_TimerFlags`
(`dword_930768`), `g_TimerValue` (`dword_930764`) and `g_TimerStart`
(`dword_930760`). **None of them is in the 8192-byte block and none is saved**:
the timer does not survive a reload, while the clock it counts against does
(day and time travel in the save slot's own header, §8).

| op | address | jumps to | what it does |
|---|---|---|---|
| 110 | 0x00405340 | `sub_41E260` | `flags = 1` — a reset. Unnamed in the table, **0 shipped sites** |
| 111 | 0x00405350 | `loc_41E2B0` | requires `!(flags & 1)`; `flags \|= 1` — **STOP** |
| 112 | 0x00405360 | `loc_41E2D0` | requires `flags & 1`; `start = clock`; `flags &= ~0x11` — **START** |
| 113 | 0x00405370 | `Timer_SetValue` 0x0041E270 | `value = field * 1000`, refused unless stopped |
| 114 | 0x004053D0 | `Timer_SetMode` 0x0041E290 | `flags = field \| 1`, refused unless stopped |
| 115 | 0x00405420 | `Timer_Elapsed` 0x0041E430 | `Var_Set(field, elapsed)` |

**The names in `tables/vm_opcodes.json` for 111 and 112 are inverted**, and are
being corrected with this reading. The table calls 111 `timer.start` and 112
`timer.stop`; the two functions they jump to say the opposite, and neither
carries a `proc` label — they are reached only by a tail `jmp`, so they are
absent from the decompilation and have to be read at the addresses the handlers
name (CLAUDE.md §1's "nothing calls it" trap). Three things settle the
direction:

* `Timer_Elapsed` returns **0** when the flags are *exactly* 1, so bit 0 set is
  a stopped timer — and 112, which stamps `g_TimerStart = g_ClockTime` and
  clears the bit, is the one that starts it running;
* `Timer_SetValue` and `Timer_SetMode` both bail unless `flags & 1`, so the
  configure pair can only precede the start;
* every one of the 12 Tetra-bomb sites reads `timer.mode 12`, `timer.set 900`,
  **then op 112** — under the table's old names, "configure the timer, then
  stop it" — and the shooting range does `shoot.end`, **op 111**, then
  `var.set.timer` into a `TEMPS n` variable it shows with `ui.highscore`.

Sites: 13 of 111, 15 of 112, 12 each of 113 and 114 (always `900` and `12`),
5 of 115, 0 of 110.

**The flags**, from `Timer_Format` (0x0041E300) and the HUD tick
(`sub_41E480`): bit 0 halted; bit 2 count **down** (the display shows
`value - elapsed`, and `Timer_Elapsed` does **not** apply it); bit 3 draw the
readout - `%2d:%02d:%02d` of **minutes, seconds and hundredths** (`v2 % 1000 /
10`), not `HH:MM:SS` as this said until 2026-10-05; bit 4 expired — set when the clock passes `start + value`,
which also **posts message 18** (`Game_RaiseEvent(43, {18})`, so a subscribed
script is what a running-out timer actually does) and freezes the reading at
the value. Mode 12 is `countdown | visible`, and with the `| 1` the setter adds
it is the only mode the shipped scripts ever ask for.

Ported as state and accessors 2026-09-02; no opcode reaches it yet
(`todo/iam-script-engine.md` 37).

Ported 2026-09-02: ops 110–115 execute on `GameState`'s timer (111 → `timerStop`,
112 → `timerStart`), and `var.set.timer` stores `Timer_Elapsed`'s three-way read.
Op 110 has **one** shipped site over the 5958-slot corpus (AREA 59: reset, mode 12,
set 900, end).

**And RUN, 2026-10-05** (`todo/drift-audit.md` S1): until then nothing called
the clock or the expiry, so the clock stood where the save left it, op 115 read
0 and no countdown ever ran out. `Game_Tick` (0x004200F0) ends
`sub_41E480(); sub_41E7A0(); Clock_Tick();` with no gate before them - every
frame, under a conversation, a screen or the pause (whose delta is 0) - and
`Session::tickClock` does the same at the end of the Session's frame.
`sub_41E480`'s HEAD is the readout: `Text_DrawBlock(0, 20, width, 50, text,
{0x28, ..., 67})` - `TEXTP_SLOT2 | TEXTP_ALIGN_8`, face 67 `'C'`, centred, the
default white; expired, it shows the value whatever the countdown bit says.
The viewer draws it after the breath gauge.

Two things the run showed:

* **`Clock_Tick` takes ONE 166-unit step a call** and carries the rest of the
  delta in its accumulator, so a frame above 5 leaves a debt that keeps
  stepping the clock through later frames - through a pause too. The engine's
  own delta is capped at 3 (BOOT 4), where the carry stays under 8 and a pause
  moves the clock one step at most; only a delta the engine cannot produce
  shows it.
* **The Tetra countdown's message 18 is the TIME-OUT.** In AREA 77 (Jaunpur
  Tetra 2) zone 1532 'bombe 1', pressed, places the first bomb and starts
  `timer.mode 12`, `timer.set 900` - fifteen minutes; when they run out the
  AREA's own handler at 16901 fades to black, `timer.stop`s, sets
  `Restart Total Tetra`, ends the shoot phase, hides the raid's people and
  sends the player back to AREA 61, the first Tetra area.

`engine/tools/timer_probe.cpp`, `verify.py: engine: script timer`.

## 7. The new game — what `IAM\START` actually says

`tools/gamestate.py`:

```
area      118  Introduction Kay'l
scene     -1
player    id 0xFFFF - no body yet
position  unset (0xFFFFFFFF)
clock     day 52 = 12 Nadim 7216, 11:10:00

list 0 carried     6 Clé Appartement Kay'l, 171 Notice Sneak
list 1 second      176 Notice Multiplan, 163 Anneaux 5
list 2 memos       empty

variables         0 of 694 non-zero
scenes resident   none
prop states       217 at 1, 453 at 3, of 670
objects shown     628 of 1032
addresses enabled 289 of 791
zones set         3834 of 4558
```

Three things worth naming:

* **The area id resolves to `Introduction Kay'l`** — `AREAS.TAG` 118. That
  single lookup is what confirms `+1414`: no other field in the block resolves
  to a sensible starting area.
* **There is no player.** The record is `0xFF`-filled, so its id reads
  `0xFFFF`, and `State_Apply` tests exactly that value and skips the entire
  spawn path — no model load, no bank list, no `Player_SetActor`. A new game
  begins with no player actor; the opening casts one.
* **Every variable is zero.** The whole of the game's remembered progress is
  the 694 variables plus four bitmaps, and the variables start empty. The
  bitmaps do not: they are authored defaults saying which zones, addresses,
  props and characters the world begins with.

## 8. The save file

`IAM\GAMES` is created at run time and is **not shipped**, so this section was
read from the writer and the reader alone — until the engine wrote one under
the golden-trace rig. It now has exactly one file behind it, and everything
below is checked against that.

```
+0                3496 bytes   the SETTINGS block (see 8a)
+3496 + 32808*n                slot n, for n in 0..255
      +0     char[32]          the profile name (byte_6A05C0, "OMK_SAVE")
      +32    u32               the day counter
      +36    u32               the time within the day
      +40    8192              the game DB, un-relocated
      +8232  24576             a frame capture for the slot's thumbnail
      =32808
total 3496 + 256 * 32808 = 8402344
```

The arithmetic is the reason to trust it: `sub_408EF0` writes the thumbnail at
file offset `32808*n + 11728`, which is `8232` into the slot, and
`32 + 4 + 4 + 8192` is `8232` exactly; `8232 + 24576` is `32808` exactly; and
the two literals `0x802800` and `0x8035A8` in the writers are `256 * 32808` and
that plus 3496. Nothing is left over.

~~**Not established:** the directory record.~~ **Settled 2026-08-29 by a file
the engine wrote.** Running the original under `tools/goldentrace.py` makes it
create `IAM\GAMES`, and that file is **8402344 bytes** — exactly
`3496 + 256*32808`. The 72-byte reading of `SaveDir_CountByName` /
`SaveDir_NameAt` needs 18432 bytes of header and gives 8417280, so the **3496
is right** and those two walk something else — **and what they walk is now
read** (2026-08-30). `SaveDir_Build` (0x00408A10) loads the file whole and
lifts four fields out of every slot into a 256 x 72 in-memory table; the
`memset` it opens with is `0x4800`, exactly 256 x 72, and the stride it steps
by is 8202 dwords = 32808, the slot size, with the first name landing at
file+3496:

| directory | | from the slot |
|---|---|---|
| +0 | `char[32]` the profile name | slot +0 |
| +32 | `u32` the day counter | slot +32 |
| +36 | `u32` the time within the day | slot +36 |
| +40 | `char[32]` the **character's name** | slot **+108** — 68 into the DB, the player record's `+8` |

**The last row said `slot +76` and "not a string" until 2026-09-06, and the
first error caused the second.** The copy is `qmemcpy(v7, v3 + 19, 0x20)` with
`v3` sitting at **slot + 32**, so `+19` dwords is +76 bytes *from v3* — which
is **slot + 108**. At slot + 76 you land in the DB's array counts, which is
binary, and that is exactly the "not a string" that got written down: a wrong
offset produced a negative result about the field, and the negative result was
recorded as a property of the field. It is the §1 trap in miniature.

At slot + 108 the three slots of `traces/games-resto.bin` all read
**`KAY'L 669`** — the player record's `+8`, the character's name (§4). And
because reincarnation replaces that record, this is the body the player was
wearing when the save was made, not a constant.

**Choosing a save does not load it.** `Charger une partie` (0x0047AC90)
resolves the row to a slot, refuses an empty one (`dl = dir[72*idx]; if (!dl)
return`), stores the index in `dword_4C09B4` and closes the screen. The load
happens later, at the top of **every script pump**:

```
sub_408410(action):                       ; the wrapper around Script_Pump
    if (!dword_4E6C7C && dword_4C09B4 != -1) {
        v1 = playerActorRec[+396];        ; one field kept across the load
        Game_LoadSave(dword_4C09B4);
        dword_4C09B4 = -1;                ; one-shot
        playerActorRec[+396] = v1;
        Screen_FadeFromColor(0xFFFFFF, 15, 0);   ; 15 frames, from WHITE
    }
    return Script_Pump(action);
```

So a load is a **pending request consumed at a safe point**, not an action the
button performs — which is why `Game_LoadSave` has exactly one caller and it
is nowhere near the interface. The fade in is from white, over 15 frames, and
`playerActorRec + 396` is the single field that survives the swap.

**How a row becomes a slot**, which is the rest of what a panel needs
(read 2026-09-06):

| | |
|---|---|
| `sub_408AA0(dir)` | the **first free slot** — walks the 72-byte records and returns the index of the first whose name byte is 0, or **−1** when all 256 are taken. A *new save* goes to the lowest empty slot, and there is no new save at all when the file is full, which is what [UI.md](UI.md) sees from the other end: `sub_47A6D0` marks the new-save row unselectable at exactly 256 |
| `SaveDir_RecordAt(dir, profile, n)` | the **n'th record matching that profile name**. So a panel's list is *filtered by player*, which is why it counts distinct profiles and why the screen carries a `Joueur :` heading |
| `sub_408DE0(dir, rec)` | `(rec − dir) / 72` — a record pointer back to its slot index |

So the confirm's two arms are `slot = firstFree(dir)` for a new save and
`slot = indexOf(recordAt(dir, profile, row))` for an existing row, and they
meet at the ring charge (§8c).

**A photograph of the original settles what the directory is FOR.** A reader
supplied a screen grab of `Charger une partie` taken against exactly this save
file, and it draws

```
Joueur : hereIsTheProfileName
KAY'L 669 - 12 Nadim 7216 - 14:14:17
KAY'L 669 - 12 Nadim 7216 - 16:08:15
KAY'L 669 - 12 Nadim 7216 - 17:14:30
```

with a framed thumbnail of the save location beside the selected row, and
*Charger une partie* / *Détruire* / *Annuler* down the right — three buttons,
which is `Nouvelle partie` hidden exactly as [UI.md](UI.md) says it is on
screen 29. So a row is **`+40` — date(`+32`) — time(`+36`)**, the heading is
`+0`, and the picture is the slot's 24576-byte tail. Rebuilding those three
strings from the file reproduces them character for character, which tests the
field, both formatters and the 41-day calendar at once.
`verify.py: save directory`. `verify.py: sim: load panel`. The header is also plainly not a
slot directory: it opens with the profile name `OMK_SAVE`, then `0280 01e0` —
the display mode, 640x480 — and only 119 of its 3496 bytes are non-zero in a
fresh file. `gamestate.from_save(path, n)` reads a slot's DB, which is what
lets a golden-trace replay start from the state a script actually ran under.

### 8a. The 3496-byte header is the SETTINGS, and every field is named

The header is not a directory and not merely "the profile block": it is the
global `byte_90E180`, and **saving a game saves your options**.

`sub_41F4C0` (0x0041F4C0) is the defaults function — it `memset`s all 3496
bytes, stamps `OMK_SAVE`, and then writes every field of the block in one run,
which is what fixes the layout. `Game_WriteSave` copies the whole 3496 over the
file's head on **every** slot save; `sub_4092A0` writes them alone (a
settings-only save); `SaveDir_Load` reads them back over the global, gated on
the magic and a **version dword at +8** (`0x10000` or `0x10001`, and a 0x10000
file has `LOWORD(dword_90E724)` cleared as it loads). There is one copy for all
256 slots, so the settings are the file's, not the save's.

Each field is named by the option row whose read hook reads it, and the option
rows come in the same order the defaults function writes them:

| off | global | option row | default |
|---|---|---|---|
| +0 | | `OMK_SAVE` | |
| +8 | `dword_90E188` | the block's version | 0x00010001 |
| +12 | `g_ScreenSize` | 2 *Résolution* — two `int16` | 640 x 480 |
| +16 | `byte_90E190` | 4 *Affichage du ciel* | 1 |
| +17 | `byte_90E191` | 5 *Affichage des ombres* | 1 |
| +20 | `dword_90E194` | 3 *Distance de clipping* | 50 |
| +24 | `dword_90E198` | 10 *Volume des dialogues* | 0 |
| +28 | `dword_90E19C` | 11 *Volume des musiques* | 0 |
| +32 | `dword_90E1A0` | 12 *Volume des effets sonores* | 0 |
| +36 | `byte_90E1A4` | 13 *Son 3D* | 1 |
| +37 | `byte_90E1A5` | 15 *Sous-titres* | 1 |
| +38 | `word_90E1A6` | 16 *Difficulté des combats* | 1 |
| +40 | `word_90E1A8` | 17 *Difficulté du shoot* | 1 |
| +42 | `byte_90E1AA` | 18 *Caméra de combat* | 1 |
| +44 | `word_90E1AC` | 23 *Sensibilité horizontale* | 20 |
| +46 | `word_90E1AE` | 24 *Sensibilité verticale* | 15 |
| +48 | `byte_90E1B0` | 25 *Souris inversée* | 0 |
| +49 | `byte_90E1B1` | 27 *Force FeedBack* | 0 |
| +52 | `dword_90E1B4` | rows 29..71 — **keyboard**, 4 groups x 14 x u32 | |
| +276 | `dword_90E294` | rows 29..71 — **mouse** | |
| +500 | `dword_90E374` | rows 29..71 — **joystick** | |
| +724 | `byte_90E454` | 720 bytes — the SHOOTING RANGE's **high scores** | |
| +1444 | `LOWORD(dword_90E724)` | the display driver's, cleared on load | |
| +1446 | `dword_90E724+2` | 6 *Niveau d'activité dans les rues* | |
| +1447 | `dword_90E724+3` | 7 *Niveau de détail* - and the CITY WEATHER's gate: `sub_4815D0` runs only at 2 (`cmp byte ptr [0x90E727], 2`; ASSETS 4e) | |

The three device tables are the decisive part, because they are **168 values
this repo had already lifted independently**: `tables/key_bindings.json` came
out of the compiled tables at 0x004C8F90 / 0x004C9070 / 0x004C9150, and both
shipped saves reproduce all 168 exactly. The offsets are not fitted either —
they are the globals' own addresses, `0x90E1B4 − 0x90E180 = 52`,
`0x90E294 − 0x90E180 = 276`, `0x90E374 − 0x90E180 = 500` — three contiguous
224-byte tables, the same 0xE0 stride the executable has between them.

**The 720 bytes at +724 were "never written and never non-zero" until
2026-09-18, and they are the shooting range's score table.** Nothing in the
save says so; the SCREEN does. `sub_4ADAD0`, the draw hook of screen 36
HIGH-SCORE's one item, bases its five rows at `ds:90E454h + param * 180` and
steps 36 bytes a row — and `0x90E454` is `byte_90E180 + 724`. So it is **four
pages of five**, each a 32-byte NAME and the time in MILLISECONDS at `+0x20`,
`4 x 5 x 36 = 720` landing exactly on +1444, the next field this table already
had. `sub_42B8E0` splits the milliseconds into minutes, seconds and
hundredths, which is what `"%d'%02d\"%02d"` prints.

What that means is worth stating plainly: **the range's high scores are saved
with the OPTIONS**, one copy for all 256 slots, not with any game. Both
shipped saves carry the table all-zero — a range nobody played into, which is
why reading the data alone said "never non-zero". Exactly the §1 shape: a
negative data result was a fact about the two captures, not about the field.
`verify.py: engine: high score` writes a copy of `save-appart.bin` with five
names and times on page 1 and reads them back off the drawn screen, so the
base, the stride and the `+0x20` are each testable.

**Its one writer is op 142 `ui.highscore`** (2026-10-11): `HighScore_Insert`
(0x00409370) puts the PLAYER RECORD's name and a `var.set.timer` time into table
`field2` - lower is better, a tie goes below, the fifth row falls off and a time
no better than five filled rows is dropped - in memory only; the table reaches
the file with the next save, which copies the whole header. Tables 1..3 are the
gallery's three levels and 0 their sum (`docs/SCRIPT_VM.md`, "142 —
`ui.highscore`").

**The two shipped saves disagree in exactly two of the 3496 bytes**, which is
what makes them evidence rather than a fixed point. `+20` is 200 in
`save-appart` and 150 in `games-resto`, and row 3's five choices are
25 / 50 / 100 / 150 / 200 — *Très loin* and *Loin*, against a default of 50.
`+1446` is 4 and 3, and row 6's choices are 0..4 — *Très important* and
*Important*. Two play sessions, two clip distances, two crowd densities, each a
legal value of its own row's list. A layout read off one file could not show
that.

Note what this settles for the port: **the crowd density and the level of
detail persist**, even though they are the two graphical options with no
`[Preferences]` ini key. `todo/options-config.md` had concluded from the
missing key that they were menu-only; they are menu-only in the *ini*, and
saved here. `verify.py: settings block`.

**And the DB inside a real save parses**, which is the part no literal could
have supplied. `traces/save-appart.bin` is the engine's own file reduced to its
3496-byte header plus slot 0's first 8232 bytes — name, day, time and the DB,
without the thumbnail — from a save made in Kay'l's apartment. Read through
`from_save` it says:

* **area 237** `Anekbah Appart Kayl`, with **scene 57** (`1-02 Appart Kayl
  Rencontre`) over it — where the save was made;
* day **52**, time 2566060: a new game starts at day 52 / 2000000 (§6), so the
  same day, later;
* `première impasse` set and `Impasse Finie` still 0 — the Impasse has
  happened, the apartment scene has not resolved;
* **`Interface` (variable 19) is 1.** That is the single value
  `verify.py: sim: area load` has to *supply*, because `ui.open` asks the
  player a question the simulator cannot answer and the capture only showed
  which arm was taken. The save records the answer, so the seed stops being a
  choice between two known paths.

`verify.py: save file` pins all of it against the fixture.

### 8b. Writing one

`Game_WriteSave` (0x00408EF0) is eleven lines, and they fix the whole shape:

```
v1 = File_LoadWhole("IAM\GAMES")          the WHOLE file, into memory
memcpy(v1, byte_90E180, 0xDA8)            the 3496-byte settings over its head
v2 = v1 + 32808*slot
memcpy(v2 + 3496, g_SaveProfileName, 32)  the slot's name
u32(v2, 882) = Clock_GetDay()             = v2 + 3528 = 3496 + 32
u32(v2, 883) = Clock_GetTimeOfDay()       = 3496 + 36
State_Save(v2 + 3536)                     = 3496 + 40, the 8192-byte DB
memcpy(v2 + 11728, sub_433090(), 0x6000)  = 3496 + 8232, the thumbnail
write(v1, 0x8035A8)                       8402344 - the whole file back
```

So a save is a **read-modify-write of one file**, never an append; the four
copies land at four offsets that tile the 32808 exactly; and every slot save
also writes the settings, which is §8a's "saving a game saves your options"
seen from the writing end.

Three functions around it complete the file's life, and each is smaller than
it sounds:

* **`SaveDir_ClearSlot` (0x004090A0)** writes exactly **one zero byte**, at
  `32808*slot + 3496` — the first byte of the name. An empty slot is an empty
  *name* and nothing else: the day, the DB and the picture stay on disk until
  something overwrites them.
* **`SaveDir_Delete` (0x00409100)** does that to every slot whose 32-byte name
  matches a profile.
* **`sub_4092A0`** is the settings-only save *and* the file's creator: when
  `IAM\GAMES` does not open it writes the 3496 bytes and extends the file by
  `0x802800` = 256 × 32808.

**The thumbnail's format is derived rather than assumed.** `sub_4331B0` blits
the back buffer into a rect `(0,0)-(127,95)`, copies `0x6000` bytes out of the
locked surface and repacks them in place, `12288` iterations — which is
128 × 96 exactly, as 128 × 96 × 2 is the 24576 the slot ends with. The three
shifts are computed from the **device's** own channel widths (`10 - greenBits`,
`15 - redBits`) into fixed destination masks `0x1F`, `0x3E0`, `0x7F00`, so
whatever the display format is, what reaches the disk is **X1 R5 G5 B5**.

**Confirmed against a frame of the original, 2026-09-06.** Decoded that way,
all three slots of `traces/games-resto.bin` come out as rooms — and slot 0's
is pixel-for-pixel the picture in the reader's screen grab of the load panel,
the apartment with its chequered floor. Mechanically the discriminating number
is the unused top bit: it is set in **0 of the 36864** pixels, where a 5:6:5
reading would set it in about half. A wrong channel order still decodes to
*a* picture, so "it looks like a room" is not the test.

**Loading is not quite the mirror.** `Game_LoadSave` (0x00408FC0) reads the
3496-byte header and *discards* it — the settings come back through
`SaveDir_Load`, separately and gated on the magic plus the version dword at
+8 — then takes the slot's name, day, time and DB and hands the DB to
`State_Apply`.

The port implements all of this in `engine/src/script/savefile.h`, with one
deliberate deviation: it does **not** write `IAM\GAMES` inside the game
directory, because `gamedata/` is input and `omk::safeOutputPath` refuses any
path under the shipped tree (CLAUDE.md §1). Saves go to a writable root
outside it and reading falls back to the shipped file, so a tree never saved
into still shows what the game would show. The one exception (2026-12-23) is
asked for by name: `--saves <game>/IAM/GAMES` shares the original's own file,
and `writeSaveFile` then writes it - only a whole save, over nothing or over
another whole save. `verify.py: engine: save write`.

### 8c. You cannot save anywhere — the save points

A reader supplied this on 2026-09-06: in Omikron you do not save from a menu,
you save at fixed spots in the world marked by a **"triple rings"** object,
by walking up and interacting with it. The shipped data says it three ways.

**Screen 30 is opened by the WORLD.** Opcode 70 `ui.open` has **241** sites
across `IAM\AREA`, `SCENE` and `GLOBAL`, and **37** of them name screen 30 —
`SAVE GAME`. Every one of the 37 is in a trigger zone's script slot **+4**,
the *activate* script that the action button runs
([`FILE_FORMATS.md`](FILE_FORMATS.md) §5b2c); **none** is in the enter or
leave slot, and nothing in the interface raises the screen at all.

**The zones name themselves.** In `ZONES.TAG`:

| | |
|---|---|
| 25 | `Sauvegarde…` — *Docks*, *Armurerie*, *Resto*, *Entrée*, *Fodo*, *Soyinka*, *Berges* |
| **2** | **`Anneaux`** — French for **rings**, which is the object itself |
| 10 | no tag |

35 sit in AREA chunks and 2 in SCENE chunks, across 33 distinct chunks.

**And every real save this repo holds was written standing on one.** The four
slots of `traces/save-appart.bin` and `traces/games-resto.bin` are in areas
237, 237, 179 and 217; each of those areas holds exactly one of the 37 zones;
and the serialised player position (§5's load conversion, without the −1 the
save side never added) is **inside that zone's quad footprint** in all four —
distance 0.0, not merely close. Two play sessions, three different rooms, and
the position lands in the trigger volume every time. That is not something a
save made from a menu could produce, and it is the strongest of the three
because it comes from bytes the engine wrote rather than from bytes it reads.

**A save point is not one-shot.** None of the 37 carries `+64`'s bit 15, the
latch that stops a zone being activated a second time — so a save point can be
used as often as you like. Worth stating because of a coincidence somebody
will otherwise chase: [`FILE_FORMATS.md`](FILE_FORMATS.md) §5b2b records that
**37 of the 4558** shipped zones carry that bit, and these are 37 *different*
zones. The two sets are disjoint.

**A save is PAID FOR, in rings.** 36 of the 37 are the same eleven-instruction
program, differing only in their two camera ids:

```
camera.set <the save point's own camera>, 2
var.set.actor_stat  -1, 5, 60        ; the PLAYER's stat 5 -> variable 60
push.i8 0 / push.var 60 / cmp.gt     ; is it greater than zero?
jmp_if_false -> media.play 990
ui.open 30, -1, -1                   ; SAVE GAME
camera.set <back>, 2
```

Stat **5** is `Actor_GetProperty`'s case 5, `record + 174` — the **anneaux**
(§4) — and object **990** is named, by the game itself,
**`ZVO P652  Anneaux Y'en a pu !`**. So the rings are the currency of saving:
no ring, no screen, and a voice line saying there are none left. All 36 use
the same stat, the same variable and the same refusal object.

The script only *tests*. Nothing in it decrements the count, so the **spend**
is inside screen 30's own code — one of the per-screen callbacks that are
dwords in a table and therefore absent from the decompilation (CLAUDE.md §1),
so it has to be read off the raw listing. That is `todo/save-support.md`
step 5's work.

**One save point is free**: zone 2476 in AREA 152 *Ix Astaroth* is
`camera.set / ui.open 30 / camera.set / end`, no gate at all — the only place
in the game you can save with no rings.

Every save point also **frames itself**, with a `camera.set` either side of
the screen, over 40 distinct camera ids.

**And the slot's 24576-byte tail is what the load panel shows.** A reader
confirms the load menu draws a picture of the player at the save location,
which is exactly the 128 x 96 X1R5G5B5 thumbnail §8b derives from
`sub_4331B0`'s blit — so that field is a live feature of the interface, not
dead space, and a port that writes zeroes there gives the load panel nothing
to draw.

**Where the ring actually goes: the confirm.** The script only *tests*, so the
spend had to be in the panel, and it is — read off the raw listing 2026-09-06,
because none of these callbacks has a `proc` label (they are dwords in a widget
table, which is also why `Game_WriteSave` reads as having no callers at all).
`Game_WriteSave` has **four** call sites in the image and all four are preceded
by the same run:

```
cmp     <the screen's +78>, -1
jnz     skip                        ; not -1 -> no charge at all
mov     dword ptr [esp+8], 5        ; property 5 - the ANNEAUX, record +174
call    Actor_Player
push    2Ch / call Game_RaiseEvent  ; event 44 -> Actor_GetProperty
jz      skip                        ; ZERO rings: no decrement...
dec     eax                         ; ...otherwise exactly ONE
push    2Dh / call Game_RaiseEvent  ; event 45 -> Actor_SetProperty
skip:
call    Game_WriteSave
```

Three things follow that neither the scripts nor a player could state:

* **An overwrite costs the same as a new slot.** A *new save* row resolves its
  slot through `sub_408AA0` and an existing row through
  `sub_408D20`/`sub_408DE0`, and both arms land on this one run.
* **Zero rings does not stop the save.** The `jz` skips the *decrement* only —
  `Game_WriteSave` is called either way. So what actually stops you saving is
  the save point's script, not the panel: reach the panel with no rings and it
  writes for free. Which is presumably why the free save point in AREA 152
  needs no special case in the panel at all.
  *(Cross-reference, 2026-11-02: [UI.md](UI.md) §3g reads a gate one step
  EARLIER — screen 30's `Sauvegarde` item (`0x004AE060`) opens
  `off_4E2FB0`, "Je n'ai pas assez d'Anneaux", instead of the slot panel when
  property 5 reads zero. The two readings are of different functions and do
  not contradict each other: the item refuses at the panel's entry, and this
  `jz` is what the confirm does if it is reached with zero rings anyway.
  Whether any route reaches it so is not established, and no check ties the
  two.)*
* **And the charge can be waived** by the screen's `+78`: not −1, no charge.

`verify.py: save points`, `save price`. For the port this fixes two things: the
save screen is reached through the zone-activate path, so binding it to a pause
key would be inventing a mechanism the game does not have; and a save has a
**price**, charged here and not in the script.

### What a save does *not* carry

Only the four items above. In particular the block is written by `State_Save`,
which **un-relocates only the six array offsets** — `a1[2..7] -= base`. The two
bio pointers at `+60`/`+64` are left absolute (§4) and the object-list pointers
are globals recomputed on load, so neither is a problem; but it does mean a
save file is not a self-contained image of what `State_Apply` produced, and a
reader must undo nothing except those six.

## 9. What survives what

| | area change | reincarnation | save / load |
|---|---|---|---|
| the 8192-byte block | yes, untouched | yes | yes |
| the player's character sheet | yes | **replaced** (op 56) | yes |
| the clock | yes | yes | yes (two u32s) |
| position / area fields at +44, +1414 | stale until the next save | — | written, then read |
| the three stored object lists | yes | yes | yes |
| list 3, the shop stock | rebuilt | — | not stored |
| actor records, scene and area blocks, script contexts | freed and rebuilt | — | rebuilt from the block |

An area change never rewrites the block; it calls `Area_SetLoadedScene` on the
one int16 for the area it is leaving or entering, and everything else it needs
it reads back out of the bitmaps (`Scene_LoadProps` replays `object.show` from
array 3, `Zones_RegisterAll` from array 5).

## 10. The reader

```bash
python3 tools/gamestate.py            # the new game, in words
python3 tools/gamestate.py --check    # the invariants, one line each
python3 tools/gamestate.py --raw      # the segment walk
```

`GameState` addresses the block by name — `st.var(i)`, `st.zone_state(z)`,
`st.object_list(0)`, `st.player_id` — and carries `relocate()` / `unrelocate()`
mirroring `State_Apply` and `State_Save`. It is what phase 6's simulator will
hold its state in, and what `verify.py` runs the invariants of §2 through.
