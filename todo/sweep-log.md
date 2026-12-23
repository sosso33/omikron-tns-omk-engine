# The full-sweep counter

## 2026-09-22: the RED CHECKS, triaged

The reader asked for the standing reds to be cleared before anything else.
The fast list is **228 checks and ONE failed**; the rest were `engine:` checks,
run by name. What they turned out to be:

| check | verdict |
|---|---|
| `licence headers` | 470 -> **474**: `src/ui/overlay.h`, `tools/body_tie.cpp`, `scripts/vita-vitagl-patch.py`, `scripts/play-golden.sh`, all named in its docstring |
| `play usage` | FIXED: five flags the usage block never named (`--fight-health`, `--rings`, `--water-cam`, and today's `--thread-bodies` / `--no-thread-bodies`) |
| `engine: ui scaling` | **the check was wrong, the code right**: its fourth source test counted the composer's blits (`== 5`) and a correct sixth arrived with the city map and the hint shop. It compares the blits that carry the filter with the blits there are, and says `N of M` rather than `False` |
| `engine: UI`, `ui item bindings` | the merged widget table's two new panels - a census step, re-baselined with the numbers attributed. `resolvable`/`ok` did not move, so every resolvable binding still resolves |
| `engine: UI`'s `disagree` | was **7**, and NOT a census step: the TERMINAL FAMILY (5, 11, 15..19), whose keypad hook the port models and `tools/sim/ui.py` does not. The keypad is eleven items three wide, so DOWN the first column is 0, 3, 6, 9, 10 - what the port reports. Named and asserted by its exact pair, as screens 7 and 9 already were |
| `sneak previews`, `ui geometry`, `engine: player jump` | GREEN on their own; the sweep log's notes about them are history |
| `engine: shoot hit` | **still red, deliberately** (`todo/shoot-patrol.md`: baselining its empty lists would be worse than the red) |

So the only red left is the one that is red on purpose.


`python3 tools/verify.py` (the whole sweep) takes upwards of half an hour —
longer than most tasks it validates. So it is **not** run per task. The rule
(CLAUDE.md §4, set by the reader on 2026-09-07):

* per task, run `verify.py --only "<name>" ...` for the checks the change could
  plausibly break, and nothing else;
* a full sweep is ADVISABLE after **5 to 10 finished tasks** - a reminder for
  the READER, who starts it when they will not be testing or asking for other
  work; an agent never starts one unasked, and at most says one is due (the
  reader, 2026-10-20: "more an advice and reminder for me than a rule for
  you" - the count is not always right either);
* record it here, so the count survives between sessions.

Increment `tasks since` when a task is finished; reset it to 0 and add a row
when a full sweep is run.

**A TASK IS ONE THING THE READER ASKED FOR, not a commit and not a step inside
one** (their correction, 2026-09-07: *"I said 5-10 tasks, not 5-10 steps"*).
Porting `Text_LayOutBlock` was one task over three steps and two commits; the
slider is one task over a five-step plan file and four commits so far. Each
adds **one**. Counting commits ran this number to 13 when about nine tasks had
been finished, which would have called for a half-hour sweep long before the
rule intends one.

**A task that changes no code does not count** (the reader, 2026-10-20): a
plan, a doc or a record has nothing a sweep could catch.

**A small follow-up to a task is not a task of its own** (the reader,
2026-10-20, of the `--remaster` preset added after the bloom and grades: "it
is small enough to not count it as a task"). Count a request when it is a
piece of work in its own right; a flag or a convenience over what was just
built rides with it.

**tasks since the last full sweep: 16** (2026-12-23: THE ORIGINAL'S OWN SAVE FILE - `--saves <game>/IAM/GAMES` written by `writeSaveFile`'s one exception; `engine: save write` extended.) (2026-12-23: THE WINDOWS BUILD - `make windows`, `windows-tools`, `windows-sdl`; `platform/datafs_posix.cpp`'s 64-bit seek and forward-slash paths; run under CrossOver.) (2026-12-19: THE VITA ON LIBGXM - `backends/gxm/`, `make vita-gxm`, G1-G5 of `todo/gxm.md`: the scene, the overlay, the posing and the tie, the pack swizzled with its mips, the remaster in Cg; `licence headers` re-baselined.) (2026-12-19: THE QUEST'S EFFECTS ON THE VITA - its preset, the post pass without its copy (`postNoCopy_`), the render thread on by default, the bench's remaster plan; `engine: gles post no copy`.) (2026-12-18: THE VITA'S RENDER THREAD - `glrelay_vita.cpp`, every GL call queued at the linker's edge under `OMK_GL_RELAY=1`; `engine: gl relay`.) (2026-12-18: THE REMASTER ON THE VITA - OMK_REMASTER in its build, the BC1/BC3 pack, the grade in the present pass, the films as H.264, `scripts/vita-remaster.sh`; `engine: gles grade present`.) (2026-12-17: THE GPU'S FRAME BY PARTS - `OMK_GLES_PARTS`, the specialised scene programs and the lighter present pass, the Vita at `-O3`; `engine: gles parts`.) (2026-12-16: THE VITA'S BENCH - the sweep's plan on the console, `OMK_BENCH_FIXED`, `OMK_GLES_GPU_WAIT`, `tools/bench_compare.py`, and the submit's time split between OMK, vitaGL and libgxm (`platform/glcount.h`); `engine: gl count`, `engine: vita bench plan`, `engine: bench replay`.) (2026-12-15: GLES'S PER-PIXEL LIGHTS BY CHUNK - `lightsOfDraw`, optimization step 40; `engine: gles light cull`.) (2026-12-14: THE REMASTER ON THE QUEST - the eyes draw the water and the reflecting floors (`remasterDrawReflected` per eye), `presentEye` through FSR, `remaster/` taken on Android, the Touch's BACK on the left trigger alone; `engine: vr remaster` added. 2026-11-29: THE REMASTER'S MISSING THREE on deko3d - the preload `813a7b1`, the ambient occlusion `a1b874b` (and every body marked a caster, a shared fix), the relief with the Switch pack's normal maps `a587067`. (Not counted, no code: the intro films' upscaled pack deleted from the card.) 2026-11-29: the DYNAMIC UPSCALE on deko3d - `setUpscaleDynamic`, the reflection read through its drawn size (`scene.frag` `streakN.zw`), every upscale dynamic on deko3d, however set (the reader's choice), the regulator reworked on four console rounds; measured on the console. 2026-11-29: THE TILED LIGHTS on deko3d - the reader's faint-neons report, the tiled modules and their variants, the Switch's tier taking per-pixel lighting under deko3d (4 a cluster, the preset's upscale), `d8d89d4`, `8b3018a` and after. 2026-11-29: the Switch NRO with both GPU backends, options row 8 choosing - `env switches`, `licence headers`, `engine: switch build` and `engine: options menu` green. 2026-11-29: deko3d D5's performance work - the scene's variants, the float present, `post_comp`, the compressed images, GLES's ladder - closed as suspended by the reader, `8df5e38` and after. 2026-11-28: deko3d D3, the dock and the Auto resolution, `c9ec9f2`.) (reset 2026-11-27 by the `--slow` sweep in the table below, at `3390578`; the twelve tasks it closed are the ones the counter listed before it: the Switch work of 2026-11-18 to 27 and deko3d D0-D4.)

(2026-10-05: CPU AGAINST THE ORIGINAL, `todo/cpu-vs-original.md` steps 1-2 and tier A (1 task so far) - `--only` over the 39 checks it could reach, one red re-pinned (`engine: profiler`, the palette textures), `engine: raster cost` new.)

(2026-10-05: three tasks of 2026-10-04 not yet counted - the full street capture and its analysis, the music ring and the crowd's release (`02271fb`, `b462128`), and RAM AGAINST THE ORIGINAL, `todo/ram-vs-original.md` steps 1-3 tier A (`657914f`..`f9fad39`). The last ran `--only` over 29 checks its cuts could reach - the walker, motion and grid family, the lift and door walks, the object and voice-over checks, the classic / Vita / release builds and the profiler's (`--jobs 6`, 394 s, M1): one red, `engine: classic build`, this task's own (two `static inline` empty tables, weak objects with constructors - PORTING A10), fixed and green alone. New: `engine: street memory`, each of its five cuts shown to fail alone.)

(2026-10-04: the two standing reds `engine: supersampling` and `engine: near clip` CLOSED, `c15c59b` - both turned by the back-face cull, not by a fault: near clip re-pinned (+18 culled pixels in the old rule's hole), supersampling's distinct-colour signature replaced, because the cull removed the wall its view was magnifying. `--exact` over the two, each shown to fail. 1 task.)

(2026-10-04: the classic Mac memory budget and G3 build (1 task), and OpenGL in the Carbon build (1 task) - `16dc4dc`; `--exact` over licence headers, engine: classic build (shown to fail with GL forced off), engine: gl1 backend and engine: frontend gateway.)

(2026-10-04: the DEBUGGING TOOLS, `todo/debug-tools.md` steps 1-7 (1 task) - `18ae78c`..`eaa6c55`; `--exact` per step over engine: profiler, profiler control, profiler gpu, release build, profiler page, plus the backends' and builds' checks each step touched (gl1, gles, renderer, classic, vita, licence, page templates/cache busting).)

(2026-10-01: THE WHAT-IF MAC PORT plan, `todo/classic-mac-port-1999.md` - docs only, no check run or needed.)

(2026-09-18: `Indices`, THE HINT SHOP on screen 30 - `todo/pending/ui-remainder-survey.md` 2a, one commit. One new check, `engine: hint shop`, shown to fail. It also touched shared code every screen walks - `ScreenComposer` gained a run-time SECTION index and `ScreenFrame::itemText`, and `tables/ui_widgets.json` was regenerated with a new CODE_NAMED panel - so `ui geometry` and `engine: UI`, which were ALREADY red for census drift, move again by +1 panel / +5 lists / +7 items. **`ui geometry` WAS GREEN and this task broke it, so it IS re-baselined** -
718/718/717/58 -> 725/725/724/59, every one of the four accounted for by that
one panel and its seven widgets, with the map counts and all three behavioural
elements unmoved. **`ui item bindings` was ALREADY red and is NOT**: measured
against the committed table it read (45, 25, 32, 32, 13) against a baseline of
(42, 24, 32, 32, 10) BEFORE this task - three string binds, one tag and three
`nofile` ahead, from the shops', MULTIPLAN's and the memo reader's own
CODE_NAMED additions that nothing re-ran. This task adds exactly **one** of
each: the confirm's copy of the footer item 0x004E2CF0 (string 6) and its copy
of the body box 0x004E2B10 (the tag), so it now reads (46, 26, 32, 32, 14).
Re-baselining it would bake in three bindings this task cannot account for.
**`engine: UI`** was red before this task too and moves by the same census:
+1 panel, +5 lists, +7 items, +1 list with a hook, +4 without. Its last
element - the port-vs-simulator DISAGREEMENT count, which is what the check
exists for - is 0 and does not move. The numbers this task added are recorded
in `tools/exetables.py`'s own comments.) (2026-09-17: THE VITA PORT, item 1 of `todo/handoff-vita.md` §2 - `omk::MeshNameIndex`, one commit, `optimization.md` step 13. Verified with `--only` over `engine: mesh name index` (new, shown to fail four ways) and the three shadow families, which cannot move because the index has **no consumer**: `play.cpp` was held by another session in the same tree, so the adoption is handed over in `pending/vita-meshidx-playcpp.md` and the frame is not faster yet.) (2026-09-17: SWIMMING - the reader's own
item, `todo/swimming.md`, steps 0 to 5 in six commits: the entry, the water
moves, the motion `sub_4A8F30`, the pitch on the drawn body, the breath gauge
(`Hud_DrawBar` mode 1, the port's last unported arm of it) and the swim itself.
One check carries all of it, `engine: water entry`, re-baselined three times and
mutation-shown each time; the play test is not yet done. It also changed code
every DRAWN BODY goes through - `rotateEuler` where the draw used `rotateYaw` -
so the next sweep is the first to run the suite over that.) (2026-09-17: FALLS
AND HEALTH - next-tasks 14+15, one commit, `todo/falls.md`.) (2026-09-17: **CORRECTED BACK TO 3 FROM 8.** A session spent entirely on MELEE counted each fault a play test turned up as its own task - the stuck camera, the frozen pose, the black bars, the throw camera, the fighters standing inside each other - and ran this number from 3 to 8. The reader: *"the task here is implementing the fight mode, so since the start of the session, 0 task is done."* Every one of those was a STEP inside one unfinished task. A fault found inside the feature being built is not a new task, it is the feature not working yet, so the counter does not move until melee is something the reader would call done. The commits are real and are listed in `todo/fight-mode.md` 15; what was wrong was the accounting. **Four checks added in that session are newer than every sweep on record - `engine: bank swap`, `engine: hold release`, `engine: fight letterbox`, `engine: fight separation` - and one row was re-baselined (`fight letterbox`'s row-240 guard, 635 -> 640).**) (2026-09-15: THE SNEAK'S EXAMINER MESSAGE - message 4 on entering the sneak's examine page, one commit; verified with `--only` over the sneak and multiplan families.) (2026-09-15: MULTIPLAN - next-tasks 12, `todo/multiplan.md`, six steps from `42e06a9` to `921fa83`, confirmed in play by the reader. Verified per step with `--only` over the multiplan, interference, I2D, shop, sneak, used-object and screen-close families; it also changed shared code - the composer's examine box now keyed on draw hook `0x004780A0`, the I2D pool flag and census, and `Session::setDataRoot` running without a crowd - so the next sweep is the first to run the whole suite over those.) (2026-09-15: THE SHOPS - next-tasks 11, `todo/shops.md`, six steps and ~20 commits from `41e9bef` to `c30b6e4`, confirmed in play by the reader. Verified per step with `--only` over the shop, UI, sneak, screen-close, pause and simulator families; it also changed code every screen walks - the dispatch's TAB/BACK gates, `UiWidgets::at`'s child merge, the 24-bit sheet loader, `Ui_DrawPanelDim` - so the next sweep is the first to run the whole suite over them.) (reset 2026-09-14 by the `--slow` sweep recorded in the table below, which measured `004d28f`. The twelve it covered are listed next, then the optimization work of 2026-09-13/14 - `todo/optimization.md` steps 2 to 9 and 4b - which this file never counted. History before this reset: ) (2026-09-13: THE RELEASED SPECTRES - `todo/released-spectres.md`: their attack left UNRESOLVED after every data-side lead closed; ported on the way the close attack (dogs bite, robbers strike) and the landing messages, GLOBAL's fall damage; the shoot family 31/32, only `shoot hit` red. Earlier: 2026-09-13: GUNMEN SEEING THROUGH WALLS - `todo/shoot-sight.md`, seven steps: the grid sight, the ray, the spectre's and the watcher's arms, the rays' two mesh skips; the shoot family 30/31 with only `shoot hit` red, as before. Earlier: 2026-09-13: THE FROZEN SHOOT CAMERA - from a real save the phase began on the airlock cutscene's fixed camera; the viewer read a resident absolute camera as newly named. Reproduced on the real path with a new `--scene-load` harness, mutation-shown, confirmed in play. The reader will run the full `--slow` sweep themselves before sleeping; the shoot family runs now.) (2026-09-13: THE SUPERMARKET'S WAY OUT - a reader's stalled exit, looping music and T-posed body after a death; the exit and the music were the `--scene-chunk` harness skipping AREA 231's record 1, proved with a new `--zone-disable` harness walked out to Anekbah; no check moved, since the change is a harness and the Session method it calls.) (2026-09-12: THREE RED SHOOT CHECKS - `shoot brain`, `entrance` and `noise`, red since the patrol and never run by it; bracketed to `5019db7` / `5019db7` / `d8f9eb4`, one real defect fixed (a pending gunman's brain ticked before his entry action), `entrance` kept alive on its route, `noise` narrowed to 240, `brain` re-baselined with record 15's delayed action explained. See todo/shoot-patrol.md 8.) (2026-09-12: THE PAUSE - the gunmen's brain and turn clips ran on a literal 1.0 instead of the frame delta the pause zeroes; verified with a paused supermarket run, 6 shots behind the menu before and 0 after, and `--only` over the shoot family.) (2026-09-12: THE SLIDE - a reader's "I just went through the ground", which was `fc34909`'s own doing meeting the port's two-soup split. `engine: walker falls` gained a fourth column - directions still sliding after ten seconds, asserted at 0 - and `stuck_probe` gained the counters behind it; the three old counts did not move. Verified with `--only` over `engine: walk`, `engine: walker falls`, `engine: airlock walk` and `player vertical`.) (2026-09-12: THE NAV EDGE - five steps, five commits, one task. It renamed the `.mpt`'s "wall segments" to the inter-floor LINKS they are, ported `sub_436BB0` and the engage's cross-floor arm, and re-baselined `engine: shoot patrol` on better numbers. Two of its checks were found WEAK rather than wrong - see `todo/shoot-navedge.md` 5 and 7 - and `patrol walk:` turned out never to have been wired into `shoot fire` at all, so the sweep this counter is waiting for will be the first to run it.) (2026-09-12: THE PATROL - `shoot.actor.action`'s commonest action, seven steps and seven commits, and one task by this file's own rule. It also re-baselined `engine: shoot fire`, `engine: shoot gunfire` and `engine: shoot patrol`, and **left `engine: shoot hit` RED on purpose** - see `todo/shoot-patrol.md`, which says why baselining its empty lists would be worse than the red. A `--slow` sweep was started on 2026-09-12 and STOPPED by the reader within a minute - it was begun on a misread instruction, not on their go, and is still owed.) (unchanged 2026-09-12: the HURT REACTION `sub_47D1F0` is shoot mode's §8 item 1, the same ONE task, and was verified with `--only "shoot fire"` plus a mutation shown to turn its new `hurt shove:` element red) (unchanged 2026-09-11: the gunmen's fire, turn, aim, guns, fall, wall test, WALK and body COLLIDER are all shoot mode's, ~15 more commits, each verified with `--only` over the shoot family, `shoot fire` and `crowd push` - the owed `--slow` sweep grows with them and still waits on the reader's go) (shoot mode is ONE task and has now run to nine steps and ~23 commits - the shot and the flight, `cc3d1f9` and `96fab56`, landed 2026-09-10 and were verified with `--only` over the shoot family and the three SFX checks, so the owed sweep now also carries two checks no sweep has ever run, `shoot fire` and `engine: shoot fire`; a sweep is OWED and is waiting on the reader's go, since their rule is that the suite catches what nobody can see rather than measuring code mid-repair - the shoot camera has now settled and been confirmed in play, so the moment has arrived) (unchanged 2026-09-09 by shoot mode steps 5 and 6 - the SAME task by this file's own rule, now at six steps and seven commits. **Two checks are newer than every sweep on record and have never been swept**: `map2d sight` and, from the shop-door work, the five the handoff already lists.) (shoot mode - next-tasks 18, steps 1 and 2, ONE task by this file's own rule - and the shop doors that would not open, omk-play 94 - it landed WHILE the second sweep ran and is NOT covered by it. That sweep, 384 checks 0 failed, measured `f92231a` and covered the cupboard's stray voice line omk-play 92, the sweep's own triage, and the two red checks that triage left; reset 2026-09-09 by the `--slow` sweep recorded below; the fourteen it covered were the shadows' orphan fix, fitted, mapped, per-pixel lighting, the shimmer, supersampling, the dither, the player's vertical in three steps, the slider-door check's parse, the door read as a cutscene, the turned lift paths, the stale `engine: scene steps` expectation, and the cupboard take), the slider-door check's parse, the door read as a cutscene (omk-play 89), the turned lift paths (omk-play 90), the stale `engine: scene steps` expectation, the cupboard take's flat reach (omk-play 91), and the cupboard's stray voice line (omk-play 92, investigated and left open). **The counter had run to 19 and that was WRONG**: the reader ran a sweep more recently than this file recorded (their word, 2026-09-09). The lesson is this file's own - a counter only survives between sessions if everyone who runs a sweep writes it down, and a session that trusts a stale number spends half an hour proving nothing.

> **ALL SIXTEEN CLOSED, 2026-09-09.** Three were genuine port faults and
> thirteen were checks or probes that had drifted from correct code. The three:
> the sneak SLIDER PAGE's navigation (`UiWidgets::at` took a `current` written
> by another screen's open callback, so the player could not leave the tab
> column), the nine-screen settle rule `tools/sim/ui.py` never got, and the
> door/press work that started the day. **Two that were filed as port faults
> were not**: `fill colour` was the probe composing the fill over the start
> menu's animated cloud, and `engine: renderer`'s A2 violation - a boundary
> apparently moving 83629 pixels - was the probe dithering one side of its own
> comparison. Both were argued from facts that were individually true, which
> is the caution worth keeping: *the port is wrong* is the expensive
> conclusion and needs the same standard of evidence as any other.
>
> Six moved no expectation at all (the dither family, `fill colour`,
> `path form`, `engine fog`, `engine: pose`, `engine: renderer`); five were
> re-baselined against a deliberate change with the cause named; and one -
> `line facing` - moved its WINDOW rather than its assertion, because
> accepting the new value would have discarded what the check was written to
> catch.
>
> **And a fix can turn passing checks red.** Repairing the slider page's entry
> broke four slider harnesses that had been green on the broken navigation:
> every one of them walked that page through the same wrong door, so the
> family agreed with itself and asserted nothing. Only running the neighbours
> caught it.

> **THE 2026-09-09 SWEEP, ATTRIBUTED - and two ways a check can lie about being
> green.** 16 failures, and the useful part is where they came from.
>
> **13 were already red**, none of them ever run: they are all `SLOW`, and the
> two sweeps recorded above were the fast list. `engine fog` (one colour level,
> 24 against 32), `engine: pose`, `engine: walk`, `engine: walker falls`,
> `engine: I2D`, `ui geometry`, `path form` (the flat's greeting beat does not
> start at all, so `Gunbl` never moves), `fill colour`, `sneak page colour`,
> `engine: renderer`, `engine: UI`, and - after the trap below - `engine:
> player program` and `line facing`.
>
> **1 was an UNCOMMITTED local edit.** `engine/tools/mesh_list.cpp` in the
> working tree moves the `id` column to the end of the line, and `engine:
> slider door` parsed that tool's output BY POSITION: zero rows matched, so it
> reported the four door meshes as their own roots instead of `SlBassin`. The
> check's own comment records the same thing happening in the other direction
> at `fc2b8d0`. Fixed by finding the fields by their LABELS - `\bid\s+`,
> `\bparent\s+`, and the token in front of `flags` - so it holds under either
> layout. **A check must not be coupled to a debug tool's printf order.**
>
> **2 were this session's**, both mechanical: `licence headers` (394 -> 395,
> the new `path_turn.cpp`) and `INDEX.md fresh`.
>
> **TRAP 1: the obvious fix for `INDEX.md fresh` destroys information.**
> Running `tools/index.py` would have committed the LOSS of six named
> functions - `Shadow_EmitBoneBlob`, `Actor_DrawShadow`, `Slider_PlaceShadow`,
> `Shadow_CloneNode`, `o3de_Enable/DisableObject` - and three hand-written
> descriptions. `readable/src` is UNTRACKED, so this machine's copy had drifted
> from `tools/renames.json`; the fix is `tools/rename.py` (6 promoted RAW ->
> NAMED, 91 occurrences) and putting the three descriptions back into their
> banners, after which the regenerated file is byte-identical to the committed
> one. This check can go red on any machine whose `readable/src` has not had
> the map applied, and the fast fix is the wrong one.
>
> **TRAP 2: A SKIPPED CHECK PRINTS `ok`.** The attribution above was done by
> running the failures in a throw-away worktree at `dcf99d7` - and `engine:
> player program` and `line facing` came back "ok" there, which read as "this
> session broke them". They had SKIPPED: both need `omk-saves/GAMES`, which is
> gitignored and so absent from a worktree, and their skip path returns
> `("skipped",), ("skipped",)` - got equals want, so the row says ok. What
> settled it was reverting all four of this session's engine changes one at a
> time and getting byte-identical failures each time. **A worktree comparison
> is only valid for checks whose inputs are committed**, and a row that says ok
> may mean "did not run".

> **A RECORDED SWEEP OF "187 checks, 0 failed" DOES NOT INCLUDE THE `--slow`
> CHECKS, and that is how one stayed red for two days.** `engine: scene steps`
> went red at `74f6f8a` (2026-09-07) - the editing-hold reading made a program
> outlive its own steps, and this check's expectation was the stale half of a
> pair that then contradicted each other - and the sweep recorded below as
> `a5b1807`, "187 checks, 0 failed", ran straight past it: it is in `SLOW`, and
> plain `python3 tools/verify.py` runs only the fast list. Pinned 2026-09-09 by
> running the check at `74f6f8a` and `74f6f8a~1` in a throw-away worktree, and
> fixed by moving the expectation onto the engine's own rule.
>
> **So the sweep this counter is counting down to is `--slow`.** A row below
> that does not say `--slow` did not test any `engine:` check, and the count of
> checks tells the two apart: the fast list is 207 checks and the whole thing
> 383 (2026-09-09; both grow).

> **AND IT HAPPENED A THIRD TIME: `engine: text scroll`, found red 2026-09-16.**
> It came up while running the neighbours of a change to the shared text path -
> which is the `--only` rule working - and reported `lists 11 items 12` against
> an expected `10, 11`. **It was not that day's doing**: rebuilt in a throw-away
> worktree at `5bdb50f`, before the memory-page work, the probe already printed
> 11 and 12. The cause is the probe counting LIST ROWS over `w.all()`, which
> walks a panel once per screen that names it - the terminals' `0x004E4108` is
> lifted under eight - so a regeneration that changed how many screens name a
> panel moved the number while the tree it claims to measure did not change at
> all. Fixed by counting DISTINCT addresses (4 lists, 5 items), which is what
> the check's own sentence asserts and is stable against re-lifting; every
> behavioural line was correct throughout (32 / 0 / -24 / 0).
>
> Two things worth keeping. **A red check reads as a finding**, so the first
> instinct is to look for what this session broke - the worktree rebuild is
> what separates "mine" from "already there", and it is cheap. And this is the
> third check whose baseline was a count over LIFTED ROWS rather than over the
> thing it describes (`engine: I2D`'s flag census and `engine: slider door`'s
> row parse were the others): **a census is only as stable as the enumeration
> under it**, which is CLAUDE.md 1's rotting-scan rule one level down.
>
> **`ui geometry` was the FOURTH, found the same afternoon** - and it had been
> red since **2026-09-15**, not since today. Attributed the same way, by
> counting the COMMITTED table instead of arguing: `HEAD` gave 698 items, 57
> panels, 40 tile maps against its baseline of 628 / 51 / 34, so MULTIPLAN's
> and the shops' CODE_NAMED children had moved it a day earlier and nothing
> re-ran it; lifting the memo reader `0x004DEFF0` then added the last +20 / +1
> / +1. Its PROSE had drifted further than its assertion - "all 411 items",
> "23 of the 35 panels" - so the check was quoting three different censuses of
> one table. **When a check's sentence and its numbers disagree, both are
> suspect**, and the cheap way to split "mine" from "already there" is one
> count against `git show HEAD:<table>`.

> **A CHECK ALREADY RED FOR ONE CAUSE MUST STILL BE RUN.** The rule came from
> a peer session on 2026-09-17 and it cost both of us something the same day.
> They skipped `engine: UI` from a neighbour run on the strength of this file's
> note that it was already red for an unrelated reason; the note was accurate
> and the inference was not, and a second cause - their own regression - sat
> hidden behind the first.
>
> Checked immediately against this tree's own deliberate red, `engine: shoot
> hit`, and it had moved too - in the FAVOURABLE direction, which is just as
> invisible. `todo/shoot-patrol.md` records it as killing nobody with four
> empty elements; it now kills TWO gunmen and has one empty element left. The
> work left on it is far smaller than its own note claims.
>
> So: **a deliberate red is a reason to read the row, not to skip it.** Exclude
> a check from a run and you learn nothing about it; run it and a changed
> failure is as informative as a new one.

> **`engine: UI` IS RED AGAIN, and again it was already red — a FIFTH census
> that drifted.** Found 2026-09-17 while running the neighbours of the fight
> work, which is the `--only` rule doing its job. It reads
> `(58, 170, 718, 645, 62, 108, 58, 0)` against a baseline of
> `(57, 166, 698, 627, 60, 106, 57, 0)`: the widget table GREW.
>
> **Not that session's doing**, and the cheap attribution is the one
> `ui geometry` established - count the committed table.
> `tables/ui_widgets.json` last moved at **`1093e9c`** (the sneak memo reader),
> which is before that session's first commit `1518a8f`, and nothing in
> `tables/`, `engine/src/ui/` or `tools/ui_tables.py` was touched in it. So
> the memo reader and the MULTIPLAN/shop CODE_NAMED children lifted more
> widgets and no sweep has run since.
>
> **Deliberately NOT re-baselined.** The invariant the check exists for - the
> two implementations DISAGREEING on a screen - is the last element and it is
> **0**. What moved is the census, and `ui geometry`'s own note is that its
> prose had drifted further than its assertion, so moving these six numbers
> without re-reading what they are meant to count would repeat that. Whoever
> next owns the UI table should re-derive them from the committed table and
> fix the sentence at the same time.

> **`engine: UI` is RED and was already red at `a5b1807`, on a clean tree.**
> Measured 2026-09-07: `disagree` is 9, not 0 - the shops, screens 21..28 and
> 32, whose current list settles on row 0 in the port and row 1 in
> `tools/sim/ui.py`. What moved is `dedd3da` (2026-09-06), which added
> "a remembered selection that is no longer pickable moves off it" to
> `UiWalk::settle()` and not to the reference. So the 2026-09-07 row below
> cannot have covered it, and the next sweep should not read this as new.

| date | what was swept | result |
|---|---|---|
| 2026-09-07 | the full sweep before `74f6f8a` (next-tasks 5) | 187 checks, 0 failed |
| 2026-09-07 | after 5 tasks: the beat hand-over, the frame-by-frame body pass, the city pool swap, the speaker's placement | 187 checks, 0 failed |
| 2026-09-09 | the READER's own run, reported in conversation and not recorded here at the time | (not recorded) |
| 2026-09-09 | a partial `--slow` over the shadows, the shimmer, supersampling and the player's vertical - stopped once the reader said a sweep was not owed | 192 ok, 1 failed (`engine: slider door`) |
| 2026-09-09 | **`--slow`, the first real one since 2026-09-07** - asked for by the reader | **384 checks, 16 failed**, 1h27m. 13 were ALREADY RED before this session, 1 was an uncommitted local edit, and 2 were this session's (both mechanical). See the note below |
| 2026-09-09 | **`--slow` again, after all sixteen were closed** - measured at **`f92231a`**, so the shop-door work (`048cdf6`..`6e76caa`) that landed while it ran is NOT covered by it | **384 checks, 0 failed**, 1h28m (15:47-17:15). The first fully green run of the WHOLE suite - the two sweeps recorded above it as "187 checks, 0 failed" were the fast list, which runs no `engine:` check at all |
| 2026-09-14 | **`--slow`, asked for by the reader** - the engine at **`004d28f`** (the optimization series, steps 2-9 and 4b), in FIVE parts: the system killed the run for low memory three times (after ~222 checks, after 139 more, after 31 more), and each later part ran only the checks without a result yet. Between parts only `tools/verify.py` changed (`4078d16`: each check in its own forked process, and `licence headers` 424 -> 432 for the eight source files the optimization steps added) | **428 entries (427 checks - `engine: airlock walk` is listed twice), 424 ok, 3 failed**, none from the optimization work: `engine: shoot hit` (red on purpose, see above), `play usage` (`--shoot` and `--shoot-health` are missing from the usage text since `862caf0` / `9d7182d`), and `engine: player jump` (1, 1, **9**, -9.0, True, **False, False** against 1, 1, 13, -9.0, True, True, True - identical on a worktree build of `46b43b2`, before the series, and with the ground grid, dirty corners and GPU present each switched off; not bracketed further) |
| 2026-09-29 | **`--slow`**, asked for by the reader ("do all three"), the engine at **`49eb8b0`** (the optimization steps 16-18, the heap-churn cuts and their records), M3, 13:38-16:07 (2h29) | **485 entries (484 checks), 478 ok, 7 failed.** `licence headers` - this session's own census step (`engine/tools/adpcm_equiv.cpp`), FIXED in `16eed70`; `engine: shoot hit` - red on purpose (above); and FIVE that are NOT this session's, each shown by running it on `70eb3a8` (the commit before any of the day's work) in a worktree and getting the SAME values: `engine: split grid` and `engine: sweep grid` (probe and hit COUNTS moved, 0 mismatches against the scan - the grids are still exact), `engine: gpu present` (the shoot phase keeps 180 of 240 frames on the GPU where it expects 3, the black fade 50 frames where it expects 226), `engine: I2D` (node and layer counts of one interface frame), `engine: sneak map` (the map draws exactly as expected - sheet, pin, two markers - and the viewer prints two new explanatory lines the check counts). Last green on them: the 2026-09-14 sweep, so they turned between then and 2026-09-27; not bisected (CLAUDE.md 4: record, and bisect only on request) |
| 2026-10-01 | **`--slow`**, asked for by the reader ("do the collision half then run the sweep"), the engine at **`631d209`** (optimization steps 29-38: the depth tie baked, the player and the sky moved by the renderer, the set prepared on a thread and the load held for it, a line decoded ahead, shared effect samples, a composed screen by its changed rows, the archives read once, the pool set once, moving meshes drawn and collided as whole meshes), M3, 12:23-13:16 (53 min) | **489 checks, 20 failed.** ONE was this work's: `engine: used object`, whose probe now prints the Session's new `session: ...` load lines and the check counted them as result rows - it skips them now, as it skips the bracketed trace, and is green alone. SIX are the standing reds of 2026-09-29: `shoot hit` (red on purpose), `split grid`, `sweep grid`, `gpu present`, `I2D`, `sneak map` - `split grid` and `sweep grid` with 0 mismatches in their in-game halves. THIRTEEN were ALREADY RED at `07efd81`, the commit this work started from - run there in a worktree, every one red with BYTE-IDENTICAL values to now, and red with `OMK_SYNC_SETS=1` too: `shoot restart`, `shoot brain`, `shoot noise`, `shoot gunfire`, `shoot patrol`, `street frame`, `per-pixel lighting`, `den locker`, `beat handover`, `scene facing`, `sprite table`, `dirty corners`, `unlimited clip`. Green on 2026-09-29 (`49eb8b0`), so they turned in the commits between `49eb8b0` and `07efd81`; not bisected (CLAUDE.md 4: record, bisect on request). A first attempt at this sweep IN A WORKTREE, beside the work, was killed: a worktree has none of the uncommitted inputs (`readable/`, built probes) and reported failures of its own |
| 2026-10-01 | **the reds closed**, asked for by the reader ("fix the red items") - each fixed and run ALONE, then its neighbours | **All 19 green, each alone; `shoot hit` stays red on purpose.** WHAT THE CODE GOT WRONG (2 causes, 6 checks): the staged-body side cull of `30d3d2e` ran in shoot phases and melee, where the game reads a body's bones off its staging - five shoot checks (`2d99e0d`, not side-culled while either is on); and the set's emitters were bound only at the top of the frame, a frame late on a boot or a save (`sprite table`). WHAT THE CHECKS GOT WRONG (13): `unlimited clip` counted the new side cull (runs with `OMK_NO_SIDECULL`); `street frame` read a frame-0 crowd line (also printed on the last frame now); `per-pixel lighting` measured past the quad and passed only on a stale black buffer until `1ff5119`; `dirty corners` measured the per-frame tie the bake retired (runs with `OMK_NO_TIE_BAKE`); `scene facing` and `beat handover` lost their bodies to the cull (no cull under `OMK_STAGE_PROBE` / `OMK_BODYLOG`); `den locker` hung on the blink against the WALL clock (a headless run's interface is on the frame clock now, and the hand's own wheel is not asserted); `used object` counted the Session's new log lines; `split grid` / `sweep grid` asserted coverage counts (`9356142`'s edge sweeps; motion timing); `sneak map` and `I2D` asserted a log and a census the 2026-09-18 UI work moved; `gpu present` the fade gate `649df20` made pixel-exact - BISECTED. Each re-baseline names its cause in the check |
| 2026-10-01 | **`--slow`**, confirming the reds closed, the engine at **`4e5313e`**, M3, 14:54-15:55 (61 min) | **489 checks, 1 failed: `engine: shoot hit`, red on purpose** (`todo/shoot-patrol.md`). Its values MOVED with `2d99e0d` and are recorded rather than re-baselined: all three gunmen's roots are found at the first sweep and BOTH 237 and 240 are hit (237 killed, death type 5), where before only 237 was - the gunmen outside the view are posed again, so the bolts down the line now meet 240 as well; the player-push row it expected (`61`, `237`) is empty. The first fully green sweep apart from that one since 2026-09-14 |
| 2026-10-02 | **`--slow`**, after the play-split series (`fad85ee`..`174b846`: the golden record enlarged, S1c, S2, S3a-S3f, S4a, S7a, S8a-c - `main` become `PlayState`, the viewer in 37 files), the engine at **`174b846`**, M3, 07:10-08:10 (60 min) | **499 checks, 3 failed, none from the split.** `engine: shoot hit` - red on purpose (`todo/shoot-patrol.md`). `engine: supersampling` (`(True, 0, True, False)`, the last element the 4x resolve's colour count) and `engine: near clip` (`(12710, 14707, 3811), 10896` against `14689`, `10878`; `run_raster`, an engine tool the split never touched) - both run in a worktree at **`98fb459`**, the commit the split started from, and red there with BYTE-IDENTICAL values. Green on 2026-10-01 (`4e5313e`), so they turned in the commits between `4e5313e` and `98fb459` (the back-face cull on the GPU, the text-scaling series, the dialogue camera work); not bisected (CLAUDE.md 4: record, bisect on request) |
| 2026-10-03 | **`--slow --jobs 6`** - the FIRST PARALLEL sweep (`verify.py --jobs N`, new in `2205413`: each check its own `--exact` process, builds serialised by a lock), asked for by the reader ("run the sweep with parallelism"), the engine at **`2205413`** (15 tasks: the filter default, the gateway, the classic Mac engine, frontend, audio and films), M1 (written "M3" at the time; corrected 2026-10-04 - this session's machine, `sysctl` says M1; the reader works on an M1 AND an M3, so each benchmark names the machine it ran on) with the Tiger VM running, 18:36-18:56 (**20 min**, against ~60 serially) | **502 checks, 5 failed.** THREE STANDING, byte-identical to their recorded values: `engine: shoot hit` (red on purpose), `engine: supersampling` and `engine: near clip` (red since 2026-10-02, recorded then). TWO THE CHECKS': `engine: gles backend` counted every `coverage` in `gles_probe`'s output and `f2875ee` added a third (the bilinear line) - the pattern now reads the plain and dithered lines only; `engine: scene facing` held diner 71's head twist to the -14 the geometry wants, and `52d947f` (2026-10-02, confirmed in play) made the head settle at HALF the turn - measured -7, re-pinned to 4-10, and the old full turn now fails it. Both found because only `engine: head look` / the filter checks had been run for those commits - which is what a sweep is for. Each re-run ALONE: green. Parallelism changed no result: every red reproduced alone |
| 2026-10-05 | **`--slow --jobs 6`**, asked for by the reader ("push then run it with parallelism") after the enhancements on GLES, the engine at **`0f90b1c`** (9 tasks since `2205413`, among them the cpu-vs-original and ram-vs-original tiers and the GLES enhancements), M1, 09:13-09:22 (**550 s**) | **518 checks, 2 failed.** `engine: shoot hit` - red on purpose (`todo/shoot-patrol.md`). `engine: slot pool` - a CRASH, not a reading: every value -1 because `omk-play` segfaulted at frame 0 (null + 0x438 in `inputMotion`, found from the macOS crash report and `atos` on a `-g` object). `f9fad39` (ram-vs-original tier A) made the `OMK_MESH_AT` instrument read `cornersOfMesh`, which the first scene PLACEMENT builds - unbuilt at frame 0, so the instrument indexed an empty table. Fixed in the instrument (the corners found by `cornerMesh`, the same ascending order, until the index exists); `slot pool`, `node rest` and `chest lid` - every check that sets `OMK_MESH_AT` - green alone. `supersampling` and `near clip`, red on 2026-10-03, are GREEN |
| 2026-10-05 | **`--slow --jobs 6`**, asked for by the reader after the Astaroth fight (`todo/astaroth.md`, five steps) and drift-audit steps S13-S15, the engine at **`c8b91c7`**, M1 (**590 s**) | **537 checks, 2 failed.** `engine: shoot hit` - red on purpose (`todo/shoot-patrol.md`). `engine: fight letterbox` - row 240 at frame 500 read **596** lit pixels against 594, the check's black-frame guard (its edge rows, the assertion that matters, unchanged at 0/600/600/0). No camera shake fires in that run and frame 500 was rendered and looked at (the fight, the player knocked down); re-pinned with a dated note, not bisected (CLAUDE.md 4), green alone |
| 2026-10-07 | **`--slow --jobs 6`**, asked for by the reader after the Quest play report's five fixes (the overlay upload, the menu stick, the pool past 64, the crowd's walkers, the crowd drawn with its street, the strafe, step 6c), the engine at **`a78d55d`**, M1 (**835 s**) | **581 checks, 9 failed - NONE from this work.** Seven fail with byte-identical figures at `88230a5`, the commit before it, run in a worktree: `engine: shoot hit` (red on purpose, `todo/shoot-patrol.md`), `engine: camera shake`, `engine: gandhar`, `gandhar head`, `gandhar grab`, `engine: dirty corners`, `sneak page colour` - standing reds, NOT investigated here. `INDEX.md fresh` - stale at the base too; `tools/index.py` rerun, two lines, green. `settings block` - green at the base: it reads `traces/games-resto.bin`, which this tree carries MODIFIED (5 settings-header bytes, from a desktop run of 2026-10-06, uncommitted, the reader's file) - the check is right, the file is not the committed one |
| 2026-10-11 | **`--slow --jobs 6`**, asked for by the reader ("yes") after eight tasks from `todo/scene-gameplay-audit.md` (rows 14/21, 9/10, 11, 13, 15/16), the engine at **`adda3f6`**, M1 (**2196 s**) | **593 checks, 8 failed - NONE from this work.** All eight fail with figures identical to the digit at `680e739`, the commit before the day's first, run in a worktree: `engine: shoot hit` (red on purpose, `todo/shoot-patrol.md`), `engine: camera shake`, `engine: gandhar`, `gandhar head`, `gandhar grab`, `engine: dirty corners`, `sneak page colour` - the seven standing reds of 2026-10-07 - and **`engine: vr frame`** (`(True, True, False, False, False, True, True)`: both eyes drawn and different, and composed, fail), red since 2026-10-07 and before this session. Not attributed further, per the rule |
| 2026-10-13 | **`--slow --jobs 6`**, asked for by the reader ("push then run the sweep") after eleven tasks - among them the readability audit and the tutorial - at **`9b7e5af`**, M1, 16:09-16:27 (**1089 s**) | **608 checks, 5 failed.** `engine: security rail` - red since before the audit's step 6, `(1, '346.5')`; **attributed 2026-10-14** to `0d5bf1e` (row 22, no drop absorbed - tested either side): a 3.9-unit step at frame 294, FALLS and LANDS tier 1, the rail holding all along. The check now counts only falls of more than a metre or never landed. And its mutation had gone BLIND at `71a53b3` (bisected): the edge tests alone no longer let him through, so it is shown to fail with the edge tests AND the old raised body - the edge tests have no single-fault guard. `INDEX.md fresh` - a banner comment corrected without regenerating `readable/INDEX.md`; regenerated. `chunk accounting` (97 -> 65 bytes, three runs -> two) and `sim: VM executes` (120 -> 118 distinct opcodes) - both moved at exactly `d845dec`, op 142 at six operand bytes (tested at `d845dec^` and `d845dec`): AREA 59's last unclaimed run was the tail of the highscore script the old length cut in half, and `dbg.dump_code` and `nop` were only ever decoded out of its surplus bytes; re-pinned with the cause, and FILE_FORMATS, RECONSTRUCTION and CLAUDE.md's 97 moved with them. `engine: used object` - red on NOISE for the third time (the mirror ops' `set.mirror.off` line, `61163b3`); its rows are now chosen by the probe's five record kinds rather than by excluding each new diagnostic. All four green alone |
| 2026-10-26 | **`--slow --jobs 6`**, asked for by the reader ("yes, then do the sweep") after twenty tasks - the remaster's audit work among them - at **`7e8d77a`**, M1 (MacBookPro17,1), `MAKEFLAGS=SDL_PKG=sdl2`, everything pre-built (**1552 s**) | **635 checks, 4 failed**, all four mended and each rerun green alone: `env switches` - `OMK_PRELOAD_DELAY_MS` (that day's instrument) not in `env.cpp`'s table, added in strcmp order (the table's `static_assert` caught a first, unsorted try); `INDEX.md fresh` - banners in `readable/src` changed without `tools/index.py` (`sub_42FF80`, `Ui_CloseSneakFamily`), regenerated; `engine: classic build` and `engine: release build` - ONE fault, red since `4eb586a` (2026-10-21): `texpack.h`'s `std::mutex`, which Retro68's libstdc++ has not (no thread model), reached by `vertexlight.cpp` through `emitterlight.h` - now `omk::Mutex` (`platform/sync.h`, an empty stand-in without threads), OMKBoot and OMKPlay link; `engine: texture pack` rerun with it. |
| 2026-10-27 | **`--slow --jobs 6`**, asked for by the reader ("run the full sweep") after six tasks - the graphics menu among them - at **`640f3c3`**, M1, the desktop viewers pre-built (**1018 s**) | **643 checks, 5 failed**, all five red since the graphics menu's steps 3a/3b, which ran their neighbours but not these: `engine: relief`, `floors`, `mist`, `ao` pinned the preset's literals (`!preset.empty() ? 2.0f`...) that 3a moved into `kRemasterPreset` - each now holds `pv("key")` and the table's row (as `engine: preload` and `smooth bodies` were mended in the task); `engine: bloom and grade` pinned GLES's variant line from before 3b's relink, which keeps the bloom variant once built (`|| bloomBuilt_`). Each rerun green alone (5 checks, 16 s), and shown to fail - the mist's table value moved, the variant line without `bloomBuilt_`. 16 checks skipped (optional inputs). |
| 2026-10-27 | **`--slow --jobs 6`**, asked for by the reader ("run the sweep") after the day's weather work - wet floors, ripples, the 3D rain and snow, the shower's sky, the GLES mist, five fixes from play - and the model viewer, at **`24663b6`**, M1 (MacBookPro17,1), `make`, `make play play-gles vulkan` pre-built (**1467 s**) | **647 checks, 0 failed.** |
| 2026-10-29 | **`--slow --jobs 6`**, asked for by the reader ("run the sweep") after sixteen tasks - the weather lists (streaks, halos, drying, drips, splashes, gusts, the hall, the grid), the darkness, the second reflecting level and its occlusion test - at **`02401998`**, M3, `make`, `make play play-gles vulkan` pre-built (**2000 s**) | **648 checks, 4 failed**. `omk lang`: the second level's menu texts written into the compiled `omktext_data.cpp` and not into `engine/lang/omk-menu.ini` (the generator then dropped them) - mended in the source, the copy regenerated byte-identical. `INDEX.md fresh`: two banners' comments edited in `readable/src` without `tools/index.py` (sub_42FF80, Ui_CloseSneakFamily) - regenerated. `settings block`: NOT the code - the working tree's `traces/games-resto.bin` differs from the committed one at +13..+15 (the header's settings) as well as +20 and +1446, a local write predating the session; the committed file is right. `engine: raster`: NOT the code - `camshot` needs Pillow, absent on this machine. `engine: shoot hit` GREEN, the red kept on purpose since 2026-09-22 no longer red. |
| 2026-10-30 | **`--slow --jobs 6`**, asked for by the reader ("do 1 to 4", item 4) after the iMac G3 work - the launch, the white menu, the fog band, the slab allocator, the one-pass fog and the films, the circuit's silent return, the crowd's LOD affines - at **`0addbe0`** plus the uncommitted steps 1-3 of that ask, M1, `make`, `make play play-gles vulkan` pre-built (**1642 s**) | **650 checks, 3 failed.** `engine: lazy collision` - INTERMITTENT, and this work's: green alone once, red alone the next time. Its lazy and eager logs differed by the instruments' cost probe (`7e560f5`, `profile: a clock read costs 0.01 us, ... new+delete 0.03 us` against `0.05 us`) - a timing in MICROSECONDS, which the check's filter of timings (`ms|MB|KB|took|fps|...`) kept; one pair in six differed. The filter now drops `\d us\b` too; green three runs in three. `INDEX.md fresh` - `readable/src` is IGNORED (`.gitignore` /readable/src), so the index is generated from each machine's local copy: this M1's banners for `0x0042FF80` and `0x0049B610` differ from the M3's of 2026-10-29, which regenerated it. Left as committed - regenerating here would turn the M3 red; the two machines' `readable/src` want reconciling. `engine: rain 3d` - RED alone: the halos' Vulkan-GLES overlap **0.782** against `> 0.8` (Vulkan 10324, GLES 9675 pixels brighter). Not this work: the same 0.782 with the crowd's mask change taken out, and nothing since `02401998` touches GLES or the halos; the halos are newer than every M1 sweep (the 2026-10-29 one ran on the M3), so most likely the M1's GPU - NOT proven, not re-pinned. |
| 2026-11-02 | **`--slow --jobs 6`**, asked for by the reader ("run the full sweep") after eleven tasks - the GL1 / iMac work of 2026-10-31..11-02, the door twin, and the day's menu work (the OMK options pages, the blit in fixed point, the cloud on the GPU and the logo's cached stretch), the engine at **`6484195`**, M3, 16:26-16:48 (**1265 s**), pre-built (`make`, `make play play-gles vulkan`) under `caffeinate -d -u -i` | **652 checks, 1 failed.** `env switches` - `OMK_NO_SET_TWIN`, read by the door-twin fix (`d08e0f6`) and never added to `env.cpp`'s table; the row added and the check green alone (132 switches). `engine: gpu cloud` green in its first sweep. `engine: classic build` skipped as ever on this machine (no Retro68), so the sprite cache's `OMK_THREADS 0` lock is compiled by nothing here. |
| 2026-11-08 | **`--slow --jobs 6`**, asked for by the reader ("lance le sweep complet") after eleven tasks - parts 4, 3 and 2 of the review, M7 and M6, the engine at **`f217edd`**, M1 (**1376 s**), pre-built (`make`, `make play play-gles vulkan`) under `caffeinate -d -u -i` | **668 checks, 2 failed.** `engine: slider journey` - a REGRESSION of this period, T7's dt = 0 in `PlayerController::nudge` (element 17: a landing of 0.0 after a parked slider's shove); found by reverting the dt, fixed by keeping dt = 0 for an airborne actor, 33 `--only` green over the sliders, walker, stairs, lifts, push and shoot landing (todo/drift-audit.md T7). `engine: rain 3d` - red alone as well and unchanged with `OMK_RECORD_FEET` and `OMK_GUNMAN_FEET`; the known M1 red, not looked at here. |
| 2026-11-12 | **`--slow --jobs 6`**, asked for by the reader ("lance le sweep complet") after nine tasks - the Mecagarde's shoot (the built-in weapon, the archives, MAP2D per area, the eye, the head bob, screen 33, the turning figure), the swept cylinder, the way to the Sham and the reincarnation's two bodies (`450cd58`..`adbbe7f`) - at **`adbbe7f`**, M1, pre-built (`make`, `make play play-gles vulkan`) under `caffeinate -d -u -i` (**1908 s**) | **676 checks, 13 failed.** FIVE THE CHECKS', mended and green alone: `exe tables`, `ui geometry`, `engine: UI`, `engine: I2D` - ONE census step, `2440fb2` bounded `sim/ui.py`'s panel scan so screen 33 (SHOOT MECA) resolved to its own panel 0x4C4578 (one list, eight items, seven selectable, a tile map) and re-pinned only `sim: ui coverage`/`ui sprites`; each count moved by exactly that panel. `play usage` - `--zone-activate` (`8368324`) never named in the usage block; added. ONE LOAD: `engine: profiler windows`, green alone. SEVEN RED ALONE - BISECTED the same day at the reader's "oui", in a worktree (`f217edd` green but for `preload`, then 8368324, 4797348, 450cd58, 13c09ad, 8b7c594, 2440fb2, 54cdc55, f2b6e67, a14237a, 52b0218, b53fb43): `engine: preload` is the MACHINE'S - red at `f217edd` too, the remaster pack read off the external disk (the pool's read and decode ~600 ms, ARESTO `still preparing` at the door); green once the pack's used parts were copied to the internal SSD (`~/omk-pack`, `full-anchor3`'s pack, 8 ms) and `omk.conf` pointed there. The other six, each to ONE commit: `engine: street memory` <- `13c09ad` (by elimination: `d179ebb` is docs, `eae132c` touches only `c_engine_rain3d`); `engine: prop place` <- `4797348`; `shoot fire` <- `f2b6e67`; `engine: head camera` <- `b53fb43`; `engine: sneak character` <- `52b0218`; `engine: spawn from tables` <- `450cd58`. ALL SIX MENDED the same day, each green alone and its neighbours run: `street memory` a REAL fault - `promoteBothSoups` appended a tilted mesh's copies a triangle at a time, doubling every soup past its shrunk size (+5.2 MB in the street, 33 meshes), and the regrown soups took the motion zone's tag; now reserved exactly and tagged `collision` (motion 1.56, collision 5.23). `shoot fire` - the probe printed the whole flag word, and the footsteps' left latch 0x80 now stays up after a walk as the engine keeps it; it prints the intents (0x2/0x4) only, shown to fail by keeping 0x4. `sneak character` - the shared loader printed `sneak: identity: character`; the colon dropped. `head camera` 20.1 -> 20.4, `prop place` 1762.0 -> 1759.2, `spawn from tables` shown 4 -> 5 (+KUM_FN, the boot body `player.become` now keeps) - re-pinned, each cause found by mutation or reading. What each showed: `shoot fire` (element 24: the forward/strafe probe leaves intents `0x80` where it wanted `0x0`); `engine: spawn from tables` (the last run's cast gains a fifth body, `KUM_FN`, count 4 -> 5); `engine: prop place` (op 98's prop at z 1759.2, wanted 1762.0, x 15199.1 against 15198.8); `engine: head camera` (camera 13's head rise 20.4, wanted 20.1); `engine: sneak character` (the identity page's character line not printed at all); `engine: street memory` (the moving meshes' rest copies over their tier-A bound); `engine: preload` (the restaurant run: three of its eight - prepared ahead, taken ready, textures up before the arrival - False). |
| 2026-11-27 | **`--slow --jobs 6`**, asked for by the reader ("run the full sweep") at the counter's 12 - the Switch work of 2026-11-18 to 27 (its console reports, the remaster's tier and BC pack, the crash at Jaunpur, Qalisar's crowd, the 3D rain and veils) and deko3d D0-D4 - the engine at **`3390578`**, M1, 17:19-17:48 (**1748 s**) | **685 checks, 2 failed, both fixed and green alone.** `engine: classic build` - a C++ STREAM in OMKPlay: `986e068` (2026-11-27) wrote `OMK_BENCH_SHOTS`' frames through a `std::ofstream` in `playbench.cpp` (`basic_filebuf::is_open`, `moneypunct`'s guards imported); through stdio now. `engine: upscale` - its part 1 still read "never the preset's", but `5d7a0ab` (2026-11-26) made the preset's upscale the PLATFORM's (`kPresetUpscale`, 1.5 on the Switch); the check now holds that rule - the preset's branch `kPresetUpscale`, 1.0 everywhere but the Switch - shown to fail with the non-Switch value set to 1.5. |
| 2026-11-14 | **`--slow --jobs 6`**, asked for by the reader ("lance le") after five tasks - the interface sounds and the object in the hand; the screens at 4K and C11 steps 1-2 (the frame slot, MoltenVK's submits off the main thread); the post-pass and the EASU; drift M4 (a body per placement record) - the engine at **`9cebbab`**, M1, 23:53-01:11 (**4734 s**) | **682 checks, 4 failed.** `engine: raster cost`, `engine: profiler windows` and `engine: preload` - GREEN alone: timings the six-way sweep loads (a frame cost, the profiler's window agreement, a preload's in-flight count). `engine: sneak` - an ERROR, not a reading: the hand's put-away line (`d5cd2bc`, this batch) printed the object's text in the game's CP1252 (`\xc7a ne marche pas.`) and the check's `text=True` read refused the byte; printed through `cp1252ToUtf8` now, `engine: sneak` and `engine: hand put away` green alone. |

> **THE 2026-09-14 KILLS, and what the isolation does and does not fix.** The
> runner kept every check's allocations alive to the end of the sweep, so
> memory only grew; `4078d16` runs each check in a forked child that exits.
> But the third kill came AFTER that change, and all three landed on a long
> software-rendered `omk-play` child (`shadow model`, `slider journey
> qalisar`, `cupboard take`, each `--frames 1000`): `cupboard take` alone
> passes, with its child peaking at 783 MB resident, on a machine already
> 3 GB into its 4 GB of swap with other sessions open. So one heavy CHILD
> can still tip a loaded machine over; a sweep killed that way is resumed by
> running the checks that have no result, not by starting again. And a
> `--list`-based resume must take the names from `CHECKS`/`SLOW` directly: the
> listing pads names to 20 columns, a longer name runs straight into its
> source column, and 58 such patterns matched nothing the first time.

The five tasks it covered were `4dffb70` (omk-play 78, the beat hand-over),
`74ed743` (the frame-by-frame pass on the body), `a02930e` (omk-play 79, the
city's pool coming back out of a building) and `fab6610` (omk-play 81, a
speaker's placement through a line), each verified with `--only` over the
checks it touches as it went.
