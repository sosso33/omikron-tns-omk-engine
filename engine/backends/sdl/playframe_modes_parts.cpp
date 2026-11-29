// SPDX-License-Identifier: GPL-3.0-or-later
// THE MODES: the pause's sound, dialogue mode, shoot mode, the quit and the pending load.
// Parts of `PlayState::phaseModes`, split out by `todo/play-split.md`;
// the phase calls them in this order.
#include "playframe.h"
#include "platform/events.h"
#include "platform/env.h"

// The pause screen stops the sound; the voices
void PlayState::modesSound() {
    OMK_ZONE("modes: sound");   // the profiler (todo/debug-tools.md 6)
    const auto& fs = *fs_;
    auto& session = *session_;

    // The script asked for a track. A LEVEL, not an event: the engine's
    // own handler skips `music.play` when the track is already going, so
    // this only acts on a change.
    // A LEVEL, not an event: the engine's own handler skips `music.play`
    // when the track is already going, so this acts only on a change.
    {
        // the engine's music level, every frame (the ramp, the dialogue
        // duck, the fade-in) - logged when it moves by a dB or more
        static double musicDbTold = -1.0;
        const double db = session.musicAttenuationDb();
        front.setMusicGain(session.musicGain());
        if (std::fabs(db - musicDbTold) >= 1.0) {
            musicDbTold = db;
            std::printf("audio: music attenuation %.0f dB (gain %.2f)%s\n", db,
                        static_cast<double>(session.musicGain()),
                        session.dialogOpen() ? " - a conversation ducks it 10" : "");
        }
    }
    if (session.musicTrack() != playingTrack) {
        playingTrack = session.musicTrack();
        std::printf("audio: music switch to %d - the stream is flushed; "
                    "one-shots already playing are NOT\n", playingTrack);
        omk::event("music.switch", {{"frame", frameNo}, {"track", playingTrack}});
        front.flushAudio();
        if (music.play(fs, adpcmTables, playingTrack, session.musicLoops()))
            std::printf("music: track %d, %.1f s%s\n", music.track(),
                        music.seconds(), music.looping() ? ", looping" : "");
    }
    mark("controller");
    // the `audio` section's own parts (14 ms a city frame on a console,
    // and nothing in it looked like 14 ms)
    const double auA = phaseNow();
    // ---- AND THE PAUSE SCREEN STOPS THE SOUND ------------------------
    //
    // Read out of screen 31's own open and close callbacks (0x004ADDB0 /
    // 0x004ADEB0), which do far more than set the pause flag: after
    // `mov dword_4E9728, 1` the open calls FOUR suspend routines, and the
    // close calls their four partners in the same order.
    //
    //     sub_46C290 / sub_46C2C0   walk the sound bank at unk_53B36C and
    //                               stop / restart every buffer in it
    //     sub_42BA70 / sub_42BA90   one streaming handle (word_4EB5F8):
    //                               `sub_46CAE0(h)` to stop, and
    //                               `sub_46CBB0(h, dword_4EB614)` to
    //                               restart FROM THE SAVED POSITION
    //     sub_42BB10 / sub_42BB30   the same for word_4EA7B8, saved in
    //                               dword_4EB610
    //     sub_412120 / sub_412140   `timeGetTime` re-baselined, so the
    //                               paused interval is never integrated
    //
    // Both stream pairs guard on `handle != 0xFFFF` and both restart from
    // a position stored on the way in - so it is a SUSPEND, not a stop:
    // the music resumes where it was rather than from the top.
    //
    // Here that is two things, because the port pulls a second of music
    // ahead into the device: stop pulling, and FLUSH what is already
    // queued - otherwise the pause is silent-eventually rather than
    // silent. `MusicPlayer::pos_` is untouched while nothing pulls, so it
    // is already the engine's saved position and the resume needs nothing.
    if (uiPause != musicPaused) {
        musicPaused = uiPause;
        if (musicPaused) front.flushAudio();
        std::printf("audio: the pause screen %s the sound (screen 31's own "
                    "open/close callbacks suspend the bank and both streams)\n",
                    musicPaused ? "SUSPENDS" : "resumes");
    }
    // Keep about a second of it in the device. The player decides what
    // comes next - including whether the track wraps - so all this does
    // is ask for more and hand it over.
    // IN QUARTER SECONDS: a whole second decoded at once costs a console
    // 25-34 ms on the frame it happens - the city's "audio" section, one
    // frame in seven. The same work in smaller pulls, a whole
    // refill only when the queue is close to running dry.
    const double musicQueued = !musicPaused && music.playing() ? front.queuedSeconds() : 9.0;
    if (musicQueued < 1.0) {
        const double want = musicQueued < 0.3 ? 1.0 - musicQueued : std::min(0.25, 1.0 - musicQueued);
        const std::size_t frames44 = static_cast<std::size_t>(want * kDeviceRate) + 1;
        std::vector<float> chunk;
        spanned("music", [&] { music.pull(chunk, frames44); });
        {
            static double musicPeakTold = 0.0; static float musicPeak = 0.0f; static std::size_t musicSamples = 0;
            for (const float v : chunk) musicPeak = std::max(musicPeak, std::fabs(v));
            musicSamples += chunk.size();
            if (musicSamples >= static_cast<std::size_t>(kDeviceRate) * 2u * 10u) {   // every ten seconds
                std::printf("audio: music peak %.3f over the last %.0f s\n",
                            static_cast<double>(musicPeak), musicSamples / (2.0 * kDeviceRate));
                musicPeak = 0.0f; musicSamples = 0; (void)musicPeakTold;
            }
        }
        front.queueAudio(chunk);
    }
    // `media.play` is an EVENT, not a level like music: each announcement
    // is one play, and the handler's `Morph_Stop()` means a second one
    // CUTS the first. That is the whole of the engine's policy here.
    phases.span["audio: music top-up"] += phaseNow() - auA;
    const double auB = phaseNow();
    for (const int mediaId : voices.poll(session.announced())) {
        const auto vo  = voiceLib.resolve(fs, mediaId);
        const auto pcm = voiceLib.decode(fs, adpcmTables, vo);
        std::printf("media.play %d (%s) -> %s%s, %.2f s\n", mediaId,
                    vo.objectName.c_str(),
                    vo.file.empty() ? (vo.image ? "IMAGES\\" : "nothing")
                                    : vo.file.c_str(),
                    vo.substituted ? " [JINGOFF3 substitution]" : "",
                    static_cast<double>(pcm.size()) / omk::kAdpcmRate);
        front.stopSound(voiceOverShot);
        // kept in its own 16-bit form, as a line's voice is (no float copy)
        voiceOverShot = pcm.empty() ? -1
            : front.openSound(1, omk::kAdpcmRate, pcm.size(), dialogueGain());
        front.feedSound(voiceOverShot, pcm);
        // ...and the TEXT. Step 13 of the handler is `Subtitle_Show` of
        // the buffer step 6 built: the record's +280 description, with a
        // `{C}` (centre) prefix when the player's ACTOR_STATE is 3 or
        // 15. Shown whatever the voice was - the JINGOFF3 substitute is
        // still followed by the line the player reads. An IMAGE (kind
        // 16) takes the other arm and shows a bitmap instead, which this
        // file does not draw.
        // A new media.play frees whatever bitmap was up, then this one
        // either loads its own or speaks.
        mediaBmp = omk::Surface{};
        if (vo.image && !vo.stem.empty()) {
            if (const auto bp = fs.resolve("IMAGES/" + vo.stem + ".BMP")) {
                mediaBmp = omk::surfaceFromBmp(omk::DataFs::readPath(*bp));
                std::printf("media.play %d is a DOCUMENT: IMAGES/%s.BMP %dx%d\n",
                            mediaId, vo.stem.c_str(), mediaBmp.w, mediaBmp.h);
            }
        }
        const auto& objs = voiceLib.objects();
        if (!vo.image && mediaId >= 0 && static_cast<std::size_t>(mediaId) < objs.size()) {
            std::string text = objs[static_cast<std::size_t>(mediaId)].description;
            const int st = player ? static_cast<int>(player->state()) : -1;
            if (!text.empty() && (st == 3 || st == 15)) text = "{C}" + text;
            mediaText = text;
            const long ms = std::max<long>(2000L, 80L * static_cast<long>(text.size()));
            mediaTextFrames = text.empty() ? 0 : static_cast<double>((ms * 30 + 999) / 1000);
            if (!text.empty())
                std::printf("media.play %d subtitle for %ld frames: %s\n", mediaId,
                            static_cast<long>(mediaTextFrames), text.c_str());
        }
    }

    // A conversation started. The world stops around one - that is the
    // engine (`Dialog_TickUI` owns the frame) - and the frontend has NO
    // dialogue UI yet, so there is nothing here that can play it. Ending
    // it is what the headless boot does to keep the chain moving, and it
    // is a STAND-IN: the line is not spoken, the replies are not offered,
    // and saying so is the point.
    // A conversation is on screen. The world stops around one - that is
    // the engine, `Dialog_TickUI` owns the frame - and NOTHING here
    // advances it. The voice plays; the player presses ENTER for NEXT,
    // then picks a reply with the arrows and ENTER. That is the same rule
    // the start menu follows and the same one `tools/omkweb.html` plays a
    // conversation by: the game never shows the NPC line and the menu
    // together, and the click that ends the line is what reveals the menu.
    //
    // Still missing, and said rather than hidden: the line and the replies
    // are printed here, not DRAWN, and the dialogue cameras and the
    // speaker's pose the web viewer carries are not wired in - so what is
    // on screen during a conversation is the world camera the script last
    // set.
    phases.span["audio: voice-overs"] += phaseNow() - auB;
    const double auC = phaseNow();
    if (session.dialogOpen()) {
        // THE PRESS BELONGS TO THE CONVERSATION. While a dialogue is up
        // the action bit is the interface's - `Dialog_TickUI` takes it -
        // and the world must not see the same press again when the
        // conversation closes. Without this the ENTER that dismisses the
        // last line was still down on the next frame, `MDACTION` matched
        // `H_STAND -> 24`, and the seller was talked to a second time the
        // instant he had finished. Marking it spent here means the button
        // has to go up first, which is the same rule the gate above
        // applies to two presses in the world.
        if (bits & omk::kUiConfirm) actionSpent = true;
        const auto& dlg = session.dialogue();
        // A new conversation: stage the speaker (the model itself is
        // loaded on `character.show`, which comes first).
        if (session.dialogue().conversation().id != speaker.conv) {
            speaker.conv = session.dialogue().conversation().id;
            speaker.ready = false;
            speaker.solved = false;
            speaker.model = session.speakerModel();
            speaker.meshes.clear();
            // The BODY is a `Staged` like any other - one `CharModel` per
            // model name, shared with whoever else wears it. The meshes
            // are copied here only for `rootTrackOf` and the report.
            CharModel* cm = charModelFor(speaker.model);
            if (cm && cm->ready) {
                speaker.meshes = cm->meshes;
                // Where he stands: the line cameras' rays, dropped onto
                // the set's own walkable floor.
                omk::TriangleSoup soup;
                if (const auto so = fs.resolve("MESHES/DECORS/" + worldSet + ".3DO"))
                    soup = omk::collisionSoup(omk::DataFs::readPath(*so),
                                              omk::SoupKind::Walkable);
                const auto st = omk::stageSpeaker(
                    session.dialogue().conversation().cams,
                    omk::lineCameraIds(session.dialogue().conversation()),
                    soup.empty() ? nullptr : &soup);
                // The authored PATH wins when the scene gives one: it is
                // where the object actually puts him, and a camera solve
                // is the fallback for a conversation whose speaker no
                // scene object drives. The staging below applies it only
                // to a body nothing else has placed.
                for (int k = 0; k < 3; ++k) speaker.at[k] = st.pos[k];
                speaker.solved = st.valid;
                // READY MEANS THE MODEL IS LOADED, NOT THAT A CAMERA SOLVE
                // FOUND HIM. `Morph_Play` runs the line on the speaker's
                // own node whatever the cameras are; the solve exists
                // only to PLACE a speaker nothing else places, and
                // `speaker.solved` carries that for the staging below.
                // Gating readiness on the solve meant a conversation
                // framed entirely off its speaker - the transcan's
                // advert, whose one camera is [2,2] - cast no rays,
                // solved nothing, and never loaded the line's .3DM: the
                // hologram played its scene clip through the whole
                // advert, "frame 95 of 0". A reader: *the character on
                // transcan is not animated correctly*.
                speaker.ready = true;
                std::printf("speaker: %s (%zu meshes, %zu corners), %d rays "
                            "converge scatter %.1f, stands at %.0f %.0f %.0f%s\n",
                            speaker.model.c_str(), speaker.meshes.size(),
                            cm->rest.corners.size(), st.rays, st.scatter,
                            st.pos[0], st.pos[1], st.pos[2],
                            st.onFloor ? " on the walkable floor" : "");
            } else {
                std::printf("speaker: no model for the conversation - "
                            "its cameras will look at nothing\n");
            }
        }
        if (dlg.lineChanged()) {
            session.clearDialogLineChanged();
            // The line's own `.3DM` drives the pose.
            speaker.voice = dlg.voice();
            speaker.tracks = omk::NodeTracks{};
            speaker.morph.reset();
            lineIdleFrame = sceneFrameLast;
            const auto lineT0 = std::chrono::steady_clock::now();
            const auto lineMs = [](std::chrono::steady_clock::time_point a) {
                return std::chrono::duration<double, std::milli>(
                           std::chrono::steady_clock::now() - a).count();
            };
            double tracksMs = 0.0;
            if (speaker.ready && !speaker.voice.empty())
                if (const auto ma = fs.resolve("MORPH/" + speaker.voice + ".3DM")) {
                    // THE BYTES THE CONVERSATION ALREADY READ for the
                    // voice: a line's .3DM runs to 3.5 MB, and reading it
                    // a second time here costs a console ~700 ms on the
                    // frame the line starts
                    // ...and STREAMED (`formats/morphstream.h`): the file's
                    // size, read so far up to `streamedFrames()`; the tracks
                    // grow with it below, every frame
                    speaker.morph = dlg.morph().empty()
                        ? std::make_shared<const std::vector<std::byte>>(
                              omk::DataFs::readPath(*ma))
                        : dlg.morphShared();
                    const auto tt0 = std::chrono::steady_clock::now();
                    speaker.tracks = omk::nodeTracks(
                        *speaker.morph, omk::rootTrackOf(speaker.meshes),
                        dlg.morph().empty() ? static_cast<std::size_t>(-1) : dlg.streamedFrames());
                    tracksMs = lineMs(tt0);
                    const CharModel* fm = charModels.count(speaker.model)
                        ? &charModels.at(speaker.model) : nullptr;
                    std::printf("  face: mesh %d, %d verts; the line supplies %s\n",
                                fm ? fm->face.mesh : -1, fm ? fm->face.count : 0,
                                fm && fm->face.valid() ? "them" : "none");
                }
            if (!conversations++)
                std::printf("--- conversation: ENTER for next, "
                            "arrows + ENTER to reply ---\n");
            std::printf("[%s, %.1f s] %s\n",
                        dlg.voice().empty() ? "no voice" : dlg.voice().c_str(),
                        dlg.lineSeconds(), cp1252ToUtf8(dlg.lineText()).c_str());
            front.stopSound(voiceOverShot); voiceOverShot = -1;   // one streamer
            front.stopSound(voiceShot);
            // THE VOICE AS IT IS DECODED: a sound that grows while it plays,
            // kept in its own 16-bit form (no float copy - on an iBook G3 the
            // copy of a 30 s line was 551 ms of the frame it started) and
            // fed below, every frame, what the stream decoded since
            const auto ps0 = std::chrono::steady_clock::now();
            voiceShot = dlg.voiceFrames() == 0 ? -1
                      : front.openSound(dlg.channels(), 22050, dlg.voiceFrames(), dialogueGain());
            voiceFed = 0;
            // WHERE A LINE'S START GOES (a line is slow to start on a
            // console) - the conversation's read and
            // decode, then this frontend's face tracks, resample, hand-over
            std::printf("line load: %s - opened and read %.0f ms (the first %zu of %d frames, "
                        "a %zu KB file), voice decode %.0f ms, face tracks %.0f ms, "
                        "into the mixer %.0f ms; %.0f ms here in all - the rest is "
                        "read as it plays\n",
                        dlg.voice().empty() ? "no voice" : dlg.voice().c_str(),
                        dlg.loadReadMs(), dlg.streamedFrames(), speaker.tracks.frames,
                        dlg.morph().size() / 1024, dlg.loadDecodeMs(),
                        tracksMs, lineMs(ps0), lineMs(lineT0));
            replySel = 0; menuShown = false; lineScroll = 0;
        }
        // THE STREAM'S NEW PIECE, every frame (`formats/morphstream.h`): the
        // conversation's tick read and decoded a little more of the line, so
        // the device gets the samples and the pose the bone tracks - `fptc`'s
        // refill, once a frame
        if (voiceShot >= 0 && dlg.pcm().size() > voiceFed) {
            front.feedSound(voiceShot, std::span<const std::int16_t>(dlg.pcm()).subspan(voiceFed));
            voiceFed = dlg.pcm().size();
        }
        if (speaker.tracks.valid() && speaker.tracks.built < speaker.tracks.frames &&
            speaker.morph && speaker.morph == dlg.morphShared())
            omk::extendNodeTracks(speaker.tracks, *speaker.morph, dlg.streamedFrames());
        if (dlg.phase() == omk::DialogPhase::Menu && !menuShown) {
            menuShown = true;
            replySel = -1;
            for (std::size_t k = 0; k < dlg.replies().size(); ++k) {
                const auto& r = dlg.replies()[k];
                if (!r.available) continue;
                if (replySel < 0) replySel = static_cast<int>(k);
                std::printf("   %s %zu. %s\n",
                            static_cast<int>(k) == replySel ? "->" : "  ",
                            k + 1, cp1252ToUtf8(r.text).c_str());
            }
        }
        // THE DIALOGUE MENU IS SILENT. `Dialog_TickUI` (0x0046A200, 388
        // lines) makes no sound call, and neither does the dispatch that
        // drives it in `Actors_TickAll`; the per-screen move/confirm/open
        // slots belong to the interface SCREENS (UI 3), and a conversation
        // is not one. Whatever a reply plays is its branch ACTION's own
        // script. The open screen's blips do not belong here.
        // THE MENU COUNTS PRESSES, so it reads the EDGES (omk-play 74).
        // On the level, one press of Enter would answer several times
        // over and one tap of a direction run the selection round the
        // list. `Game_Frame` hands the dialogue `dword_90E0E0` - a word
        // ZEROED EVERY FRAME and rebuilt by the per-action callbacks (the
        // label-less `or al, N` family at 0x42B8F0, table entries nothing
        // calls directly) - and the call site splices the RAW word in for
        // exactly two bits:
        //
        //     case 2: Dialog_TickUI(2, dword_90E0E0 | dword_4E9718 & 0xC);
        //
        // 0xC is bits 2 and 3, which elsewhere nudge a camera by 6.0 a
        // frame. Splicing the raw word in by name for those two is only
        // meaningful if `dword_90E0E0` is NOT raw - so the confirm and the
        // menu steps are edges, and the two camera bits are the exception
        // the engine had to write out.
        if (edgeBits & omk::kUiConfirm) {
            if (dlg.phase() == omk::DialogPhase::Menu) {
                if (replySel >= 0 &&
                    replySel < static_cast<int>(dlg.replies().size())) {
                    session.dialogChoose(dlg.replies()[
                        static_cast<std::size_t>(replySel)].branch);
                }
            } else {
                // The press that leaves a line: `Dialog_TickUI` case
                // 2/7/8 -> `Morph_Stop`, which stops the voice buffer.
                front.stopSound(voiceShot);
                voiceShot = -1;
                session.dialogNext();
            }
        } else if (dlg.phase() == omk::DialogPhase::Menu &&
                   (edgeBits & (omk::kUiUp | omk::kUiDown))) {
            // Step to the next AVAILABLE reply, the way `Ui_MoveSelection`
            // steps over an unselectable row.
            const int n = static_cast<int>(dlg.replies().size());
            const int dir = (edgeBits & omk::kUiDown) ? 1 : -1;
            for (int step = 1; step <= n; ++step) {
                const int c = ((replySel + dir * step) % n + n) % n;
                if (dlg.replies()[static_cast<std::size_t>(c)].available) {
                    if (c != replySel) replySel = c;
                    break;
                }
            }
        }
        if (!session.dialogOpen())
            std::printf("--- conversation over ---\n");
    }

    phases.span["audio: conversation"] += phaseNow() - auC;
    mark("audio");
}

// Dialogue mode
void PlayState::modesDialogue() {
    OMK_ZONE("modes: dialogue");   // the profiler (todo/debug-tools.md 6)
    // ---- DIALOGUE MODE, and the bug its absence caused ---------------
    //
    // `Actor_EnterDialogueMode` (0x00468DE0) and `Actor_LeaveDialogueMode`
    // (0x00468E80) bracket every conversation, and both end with a BANK
    // SWITCH on the player's channel:
    //
    //     enter: Perso_SetInputEnabled(channel, 0)
    //            SetPersoBankGroup(channel, Cef_FindGroupById(bank, 400))
    //     leave: SetPersoBankGroup(channel, Cef_FindGroupById(bank, 100))
    //            Perso_SetInputEnabled(channel, 1)
    //
    // H1AVNT has both (`engine/tools/dialog_bank.cpp`): group id 400 is
    // the 15-entry dialogue group, and id 100 is the bank's DEFAULT group
    // (`flags & 1`), 44 entries, default `H_STAND`/`MDSTAND` - adventure
    // mode. `SetPersoBankGroup`'s memset clears the channel's queue and
    // latches and its `gotoMove` re-enters that default, which is the
    // SAME guard `sub_465D30` uses at the end of a successful take: the
    // held word must CHANGE before anything matches again.
    //
    // That is what stops the ENTER which dismisses a conversation's last
    // line from falling straight through into the take. `ActorRuntime`
    // carries both functions, and without these calls the viewer never
    // enters dialogue mode, never leaves it, and a shop seller's dialogue
    // finished with Enter still held runs the take graph
    // (MDACTION -> MDGETOBJ -> H_WAITOB -> MDPUTSNK) on the next frame.
    //
    // The transition is tested HERE, after the block that may have ended
    // the conversation, so the leave lands on the SAME frame the dialogue
    // closes - one frame later would be one frame too late, because the
    // MDACTION gate above runs before this point in the next frame.
}

int PlayState::modesShoot() {
    OMK_ZONE("modes: shoot");   // the profiler (todo/debug-tools.md 6)
    const auto& fs = *fs_;
    auto& optMenu = *optMenu_;
    auto& in = *in_;
    auto& inv = *inv_;
    auto& session = *session_;
    bool done = false;
    do {
        // ---- SHOOT MODE, the same shape one subsystem over ---------------
        //
        // `shoot.begin` / `shoot.end` (ops 80/81) are decisions the Session
        // makes (`actor/shootmode.h`); what a frontend owes them is the three
        // installs `Shoot_Enter` does and `Shoot_Leave` undoes: the player's
        // `ACTOR_STATE` 3 with `.CTL` group 200, input scheme 2, and camera
        // mode 4. Nothing here calls the AI - `actor/shoot.h`'s brains are
        // still unwired for the generic arm (`todo/standing-unknowns.md` 2) -
        // so what this draws is the MODE, not a gunfight.
        modesShootEnterLeave(in);
        // THE GRID FOLLOWS THE AREA. `Map2D_Load` runs in `Area_TickLoad`
        // with the area's own +106 name, so an `area.goto` made while a phase
        // goes on - suspended and resumed, never left: the Mecagarde's
        // archives, 63 'ARCHIV03' -> 66 (none) -> 67 'ARCHIV05' -> 69 (none)
        // -> 180 'CSLEV-3' - puts the NEW area's grid (and radar) in, or none.
        // The port loaded it at `Shoot_Enter` only, and AREA 67's and 180's
        // gunmen walked AREA 63's floors.
        if (shootMode && session.mapName() != shootMapLoaded) {
            const std::string& mp = session.mapName();
            shootMapLoaded = mp;
            shootMap = omk::Map2d{};
            shootField = omk::ShootField{};
            radar.load(*fs_, mp.empty() ? std::string() : mp + ".MPT");
            const bool ok = !mp.empty() && shootMap.load(fs_->read("MAP2D/" + mp + ".MPT"));
            std::printf("frame %ld: MAP2D %s - the area's own grid on its load (%s)\n", frameNo,
                        mp.empty() ? "(none)" : (mp + ".MPT").c_str(),
                        ok ? (std::to_string(shootMap.floors().size()) + " floors").c_str()
                           : "no grid");
            omk::event("shoot.map", {{"frame", frameNo}, {"map", mp.empty() ? "-" : mp},
                                     {"floors", ok ? int(shootMap.floors().size()) : 0}});
        }

        // ---- THE PLAYER'S SUSPEND AND RESUME (todo/drift-audit.md S7) ----
        //
        // `shoot.player.suspend` (op 116, 0x4050E0 -> 0x422950, read from the
        // image), the player half of `Shoot_Leave` and no more:
        //   the held object dropped (`ObjectSlot_Free`, `Actor_ReleaseObject`)
        //   sub_44CDB0(0)                     the bolts in flight freed
        //   sub_436D20(node)                  his body SHOWN again
        //   SetPersoBankGroup(default group)  - and NOT ACTOR_STATE 1
        //   sub_47CE70()                      the shooter cleared
        //   dword_910358 = 1.0                (already 1.0; not modelled)
        //   UI_CloseAllScreens()              the HUD screen closed
        //   g_PlayerBehaviourOff = 1          every gunman's brain stops
        //   Input_InstallScheme(0)
        // with no camera request: the script's own cameras follow (the
        // ladders' `camera.set.at_address`). NOT the gunmen's teardown, NOT
        // `aventure.scx`, NOT `g_ShootMode` - the phase goes on.
        //
        // `shoot.player.resume` (op 117, 0x405130 -> 0x4229C0), the player
        // half of `Shoot_Enter`: ACTOR_STATE 3 and group 200, the HUD screen
        // by property 7 (33, or 34 with `Hud_Refresh`), his body hidden again
        // (`sub_436CE0`), `Camera_Request(4)`, `sub_47CC70` the mover, event
        // 48 and `Shoot_InitWeapon` (the gun back in his hand: the wrapper
        // sets `dword_4E6C84` when the hand is empty, which suspend made it),
        // `g_PlayerBehaviourOff = 0`, scheme 2. NOT the record zeroed, NOT
        // the type or health re-read, NOT `shoot2.sfx`, NOT the radar or the
        // MAP2D load, NOT `Shoot_Enter`'s closing `Shoot_TickPlayer`.
        //
        // Outside a phase the engine's resume writes through a null record
        // table (`g_ShootRecords + idx * 192 + 0x54`); the port applies the
        // flag only and does nothing to the player.
        if (session.shootMode().suspends() != shootSuspendsSeen) {
            shootSuspendsSeen = session.shootMode().suspends();
            const bool bankDone = shootSuspendBankDone;
            shootSuspendBankDone = false;
            if (shootMode && player) {
                const int bolts = projectiles.live();
                projectiles.clear();
                if (!bankDone) player->suspendShootMode();
                omk::shootMoveLeave(shootMover);
                hudWalk.reset();
                shootCameraLive = false;              // his body drawn again
                front.setRelativeMouse(false);
                playerCamId = -2;                     // as `Shoot_Leave`: the next script camera applies
                in.installScheme(0);
                std::printf("frame %ld: shoot.player.suspend - %d bolt%s freed, the bank's "
                            "default group, HUD closed, scheme %d, every gunman's brain OFF "
                            "(ACTOR_STATE stays %d)\n", frameNo, bolts, bolts == 1 ? "" : "s",
                            in.group(), static_cast<int>(player->state()));
            }
        }
        modesShootResume(in);

        modesDialogEnterLeave();

        {
            if (addrSeen.empty()) {
                addrSeen.assign(791, 0);
                for (int k = 0; k < 791; ++k)
                    addrSeen[static_cast<std::size_t>(k)] =
                        static_cast<std::uint8_t>(state.bit(omk::StateArray::AddressEnabled, k));
            } else {
                for (int k = 0; k < 791; ++k) {
                    const auto now = static_cast<std::uint8_t>(
                        state.bit(omk::StateArray::AddressEnabled, k));
                    if (now == addrSeen[static_cast<std::size_t>(k)]) continue;
                    addrSeen[static_cast<std::size_t>(k)] = now;
                    std::printf("frame %ld: ADDRESS %d %s\n", frameNo, k,
                                now ? "ENABLED - a place the scripts can send him now"
                                    : "disabled");
                }
            }
        }
        // `ui.highscore` (op 142): `HighScore_Insert` into the SAVE HEADER's
        // table, which is the one the board draws and the next save writes,
        // then `UI_LoadScreen(36, table, -1)` - which returns at once when 36
        // is already up (`if (*(v3 - 29) == a1) return 1`), so level 3's
        // second call (table 0, the total) inserts and leaves the page at 3.
        // The script does NOT park: the open is asked for as a player screen.
        // The engine keeps three screen slots and this viewer one, so a board
        // asked for over another screen waits for it to close - the port's
        // limit, not the engine's.
        for (const auto& h : session.takeHighScores()) {
            std::array<omk::SettingsBlock::HighScore, 20> t{};
            if (saveSettings) t = saveSettings->highScores;
            else
                for (std::size_t k = 0; k < t.size(); ++k)
                    t[k] = {highScores[k].first, highScores[k].second};
            const int row = omk::insertHighScore(t, h.name, h.score, h.table);
            if (saveSettings) saveSettings->highScores = t;
            for (std::size_t k = 0; k < t.size(); ++k) highScores[k] = {t[k].name, t[k].ms};
            if (row >= 0)
                std::printf("frame %ld: HighScore_Insert - '%s' %d'%02d\"%02d into table %d "
                            "row %d\n", frameNo, h.name.c_str(), static_cast<int>((h.score / 60000) % 60),
                            static_cast<int>((h.score / 1000) % 60), static_cast<int>((h.score % 1000) / 10), h.table, row + 1);
            else
                std::printf("frame %ld: HighScore_Insert - %d ms makes no row of table %d\n",
                            frameNo, static_cast<int>(h.score), h.table);
            const bool up = walk && openScreen == omk::screen::HighScore;
            if (!up && highScore.openPage < 0) highScore.openPage = h.table;
        }
        if (!walk && highScore.openPage >= 0 && playerScreen < 0) playerScreen = omk::screen::HighScore;
        // `OMK_POST_MESSAGE=M@F`: an INSTRUMENT - message M posted from the
        // player on frame F, as a hit posts message 0 to the hurt handler
        // (`verify.py: engine: close all`)
        {
            static int pmMsg = -2, pmFrame = -1;
            if (pmMsg == -2) {
                pmMsg = -1;
                if (const char* e = omk::envStr("OMK_POST_MESSAGE"))
                    if (std::sscanf(e, "%d@%d", &pmMsg, &pmFrame) != 2) pmMsg = -1;
            }
            if (pmMsg >= 0 && frameNo == pmFrame) {
                const bool ran = session.postMessage(pmMsg, session.playerActor());
                std::printf("frame %ld: OMK_POST_MESSAGE - message %d posted, %s\n", frameNo, pmMsg,
                            ran ? "to its handler" : "no handler subscribes");
            }
        }
        // op 137 `ui.close_all` - `UI_CloseAllScreens`: the open screen's own
        // close, which the walk's close below then takes by its screen
        if (session.takeCloseAllScreens() > 0) closeAllScreens("op 137 ui.close_all");
        // A script asked for a screen, or the PLAYER did. Which screen is the
        // SESSION's answer or the special move's, never this file's.
        if (!walk && (session.pendingUiScreen() >= 0 || playerScreen >= 0)) {
            const bool fromScript = playerScreen < 0;
            const int want = fromScript ? session.pendingUiScreen() : playerScreen;
            playerScreen = -1;
            // ...with the interface's OWN selections, which outlive the
            // walk. `list+2` is a field of a static record in the engine's
            // data segment: seeded by the linker, written by
            // `Ui_MoveSelection`, overwritten only where an open callback
            // writes it, and never reset. So the device remembers the verb
            // you last used and the row you were on across closing and
            // reopening it, and a walk built fresh each open would forget.
            auto fresh = std::make_unique<omk::UiWalk>(uiWidgets, uiLists);
            // The load panel's directory, so its rows have something to be.
            // `Ui_BuildLoadPanel` calls `SaveDir_Build` itself in the OPEN
            // callback, which is why it is read here and not once at start-up:
            // a save written during this run has to show up next time the
            // panel opens.
            // Which file is chosen from the sizes, not by reading it: the
            // whole ~8.4 MB was read twice here only to test it for empty.
            const std::string games = omk::saveFileInUse(savesPath, dataRoot + "/IAM/GAMES");
            loadPanelState = omk::buildLoadPanel(omk::saveDirectory(games, uiWidgets));
            loadPanelState.path = games;
            fresh->attachLoadPanel(&loadPanelState);
            // `Ui_BuildLoadPanel` runs in the OPEN callback and lays the
            // shared panel out differently for each of its two screens - 29
            // puts `Charger une partie` in the top slot and hides `Nouvelle
            // partie`, 30 does the opposite. Re-applied per open for that
            // reason.
            omk::applyLoadPanelLayout(uiWidgets, want);
            // The player's ANNEAUX, which the save screen's `Sauvegarde`
            // refuses without. `Actor_GetProperty` case 5 is the player
            // record's +174, and `GameState::rings` reads it.
            fresh->setRings(state.rings());
            // ...and whether `Images\\<resident set>.bmp` EXISTS, which is
            // what `sub_49D9E0` tests with `fopen` and what decides whether
            // `Lire plan` opens a page or bounces straight back to the
            // Inventaire tab. The walk cannot reach a file, so it is told.
            //
            // THE BITMAP ALONE. The city-table lookup is a separate step and a
            // miss there is not a refusal - it leaves `dword_4DECFC` at -1 and
            // the page stands, showing the bitmap with no pin on it. Only the
            // `fopen` bounces.
            {
                const std::string stem = session.setName();
                const bool have = fs.exists("IMAGES/" + stem + ".bmp");
                fresh->setCityMap(have);
                // Said once per open of the SNEAK, because a map that refuses
                // looks exactly like a map that is broken: the page bounces
                // with the refusal sound either way. Only four sets ship a
                // bitmap - ANEKBAH, QALISAR, JAUNPUR, LAHOREH, one AREA each,
                // the four cities' main streets - so on a rooftop, in the
                // Impasse or inside any building the engine bounces too.
                if (want == omk::screen::Sneak)
                    std::printf("sneak map: standing in set '%s' - %s\n", stem.c_str(),
                                have ? "Images/" "<set>.bmp exists, `Lire plan` opens"
                                     : "no Images/<set>.bmp, `Lire plan` bounces "
                                       "back (only the four cities' main-street "
                                       "sets ship one)");
            }
            // whatever is held on the frame it opens does not count as input
            // to it (see the gate in the walk's dispatch below)
            screenOpenBits = bits;
            if (!fresh->open(want)) {
                // A script's screen must be in the tree - the boot depends on
                // it. The PLAYER's need not be fatal: `sub_0046ADF0`'s own
                // failure arm raises event 26, logs "cant start sneak" and
                // returns, and the game carries on.
                if (fromScript) {
                    std::fprintf(stderr, "screen %d has no panel in the tree\n", want);
                    return 1;
                }
                std::printf("cant start sneak: screen %d has no panel in the "
                            "tree - event %d\n", want, omk::kEventSneakClose);
                inv.closeList();
            } else {
                walk = std::move(fresh);
                openScreen = want;
                screenFromScript = fromScript;
                // HIGH-SCORE's open callback, 0x004AD9A0 (no `proc` label; read
                // from the image): `+4 == -1` becomes 0; page 0 clears screen
                // flag 0x20000008 and returns; pages 1..3 set it,
                // `Ui_ScreenString(screen, buf, +0x78 ? 0 : 1, -1)` -
                // `UI_LoadScreen`'s third argument, which op 142 passes as -1,
                // so ALWAYS string 0, "Felicitations ! Votre score a ete
                // homologue." even for a time that made no row - then
                // `sub_466B60(player)` when a screen holds him (it undoes the
                // state-9 hold `UI_LoadScreen` put on him BEFORE calling this),
                // `Ui_StartOscillator(0, -1, buf)` (the message, period 5000)
                // and `Ui_StartOscillator(5, 10000, screen)`, whose expiry
                // 0x0042B7E0 writes the screen's `+8 = 3`: it closes itself.
                // Flag 0x20000008 has no reader in `UI_TestScreenFlag`'s nine
                // callers nor any direct `+0x70` test - stored, not consumed.
                if (want == omk::screen::HighScore) {
                    const int page = highScore.openPage == -1 ? 0 : highScore.openPage;
                    highScore.openPage = -1;
                    walk->setHighScorePage(page);
                    highScore.released = false;
                    if (page >= 1 && page <= 3) {
                        const auto txt = omk::iamStrings(fs, "IAM/" + uiWidgets.textFile(want));
                        highScore.message = txt.empty() ? std::string() : txt[0];
                        highScore.messageLeftMs = 5000.0;
                        walk->startCloseTimer(10000.0, "high score");
                        highScore.released = true;
                    }
                    std::printf("frame %ld: screen 36 HIGH-SCORE at page %d%s\n", frameNo, page,
                                highScore.released ? " - message posted, the player released, "
                                             "closes in 10000 ms" : "");
                }
                // `ui.open`'s own `dword_4C0B64 = param` when it is not -1
                // (SCRIPT_VM 70) - the inventory channel's OPEN LIST, which
                // every shop site sets to 3, its stock. The bank's binder then
                // overrides it with event 25 on list 0 (`sub_42ADD0`).
                if (fromScript && session.pendingUiParam() != -1)
                    inv.openList(session.pendingUiParam());
                // THE SLIDER PAGE'S HOOK, 0x0049D4D0, on the frame screen 7
                // opens: `if (dword_6A17CC != -1)` resolve it with
                // `sub_40E630` and call `sub_452570` at once - the journey
                // starts without the menu being used. That is what "called
                // by a destination -> transported directly" is.
                // THE SNEAK'S OWN OPEN FORGETS IT. `Ui_OpenSneakFamily`
                // (0x0049B400, the open callback of screens 0, 7 and 9)
                // writes `dword_6A17CC = -1` in its parameter-0 arm - the
                // SNEAK's, beside the setek/anneau/imager previews and
                // `UI_LoadScreen(35)`. So a destination is remembered only
                // from its row to the boarding: "Appel du slider" (which
                // never writes it) always finds -1, and boarding opens the
                // menu - destination or Manuelle - as the original does. The
                // engine never clears it at the dismount.
                if (want == omk::screen::Sneak && calledDestination >= 0) {
                    calledDestination = -1;
                    std::printf("slider: the sneak opens - Ui_OpenSneakFamily "
                                "forgets the remembered destination (dword_6A17CC "
                                "= -1)\n");
                }
                if (want == 7 && boarded && calledDestination >= 0) {
                    walk->requestTravel(calledDestination);
                    std::printf("slider: screen 7 - a destination was "
                                "remembered (row %d), the journey starts\n",
                                calledDestination);
                }
                std::printf("frame %ld: screen %d %s - arrows move, ENTER confirms, "
                            "TAB closes\n", frameNo, openScreen,
                            fromScript ? "is asking" : "opened by the player");
                omk::event("screen.open", {{"frame", frameNo}, {"screen", openScreen},
                                           {"script", fromScript ? 1 : 0}});
                // The screen's own sounds, by slot. Which slot is which is
                // `sub_482FE0`'s answer - it dispatches on the INPUT BIT - not
                // a guess from the file names. Nothing plays when a screen
                // opens: the engine has no such slot (the MOVE sound there
                // would be fired at the wrong moment).
                sndMove    = loadSlot(openScreen, omk::UiWidgets::kSoundMove);
                sndConfirm = loadSlot(openScreen, omk::UiWidgets::kSoundConfirm);
                sndBack    = loadSlot(openScreen, omk::UiWidgets::kSoundBack);
                sndClose   = loadSlot(openScreen, omk::UiWidgets::kSoundClose);
                // ...and slot 4, played as it comes up: `Ui_BeginScreen`'s
                // last call, `sub_483110` (`UiWidgets::kSoundScreen`).
                if (const auto own = loadSlot(openScreen, omk::UiWidgets::kSoundScreen);
                    !own.empty()) {
                    blip(own);
                    std::printf("screen %d: its own sound (slot 4, `%s`)\n",
                                openScreen,
                                uiWidgets.soundName(openScreen, omk::UiWidgets::kSoundScreen).c_str());
                }
                // ...AND THE SNEAK CALL ANSWERS ITSELF ON THE WAY IN.
                // `Ui_OpenSneakFamily`'s param-2 arm ends `call sub_42B560`,
                // so the screen hands its preset -1 back the moment it is up
                // and the parked script runs on with the device still on
                // screen. Without this the port waited for a person to close
                // it and the call's own `dialog.start` never ran - the game
                // showed an empty videophone.
                if ((fromScript || callHarness) && openScreen == omk::screen::Videophone) {
                    std::printf("screen %d VIDEOPHONE answers itself (-1, "
                                "`UI_SendAnswer` in its own open callback) - "
                                "the script runs on with the call up\n",
                                openScreen);
                    session.answerUi(-1);
                    videophoneCall = true;
                    callHarness = false;
                    if (callPending >= 0) {
                        session.harnessStartDialogue(callPending);
                        callPending = -1;
                    }
                }
            }
        }

        // a host keyboard while the name field has the focus (the Quest's;
        // a no-op on every other frontend - `Frontend::fieldKeyboard`)
        front.fieldKeyboard(walk && walk->nameFieldFocused());
        modesScreenWalk(in, optMenu, inv);

        mark("input, ui, shoot");
        done = true;
    } while (false);
    return done ? phase::Continue : phase::EndLoop;
}

// SHOOT MODE entered or left - `Shoot_Enter` / `Shoot_Leave` kept in step with the Session (from `modesShoot`)
void PlayState::modesShootEnterLeave(omk::Input& in) {
    auto& session = *session_;
    const auto& fs = *fs_;
    if (session.shootMode().active() != shootMode) {
        shootMode = session.shootMode().active();
        if (player) {
            if (shootMode) player->enterShootMode();
            else           player->leaveShootMode();
        }
        if (!shootMode) dropLibrary(shootRt);   // `aventure.scx` back
        in.installScheme(shootMode ? omk::ShootMode::kInputScheme : 0);
        // ---- THE CAMERA, and it belongs HERE ------------------------
        //
        // `Shoot_Enter` ends with `Camera_Request(4, ...)` and both
        // camera actors set to the player, so ENTERING SHOOT MODE
        // installs the first-person camera full stop - it is not
        // something the `--shoot` harness does.
        //
        // In that harness alone, reaching the supermarket phase through
        // the game's own script would log:
        //
        //   frame 3219: editing over - the camera HOLDS its last frame
        //               (mode 13, no active camera, autocameraplayer 0)
        //   frame 3221: SHOOT MODE ENTER - ACTOR_STATE 3, scheme 2
        //
        // - the mode on, the scheme installed, and the camera never asked
        // for, so the view stays on the cutscene's last framing with the
        // player standing in it (`todo/omk-play.md` 97d).
        //
        // `camera_presets.json` row 4: eye (0,0,0) - ON the player - and
        // target (0, 0, 787.4016), the aim 20.00 m ahead, fov 75, with
        // every smoothing divisor ZERO so it does not lag him.
        if (shootMode && player) {
            const float eye[3] = {0.0f, 0.0f, 0.0f};
            const float at[3]  = {0.0f, 0.0f, 787.4016f};
            player->setCameraOffsets(eye, at, 75.0f);
            shootCameraLive = true;
            shootPitch = 0.0f;
            // ...AND THE CAMERA ALREADY THERE IS NOT A NEW ONE. The follow
            // arm below gives the view away whenever the script's camera
            // id differs from the last one APPLIED - its labelled reading
            // of a script camera outranking mode 4. But an ABSOLUTE camera
            // is never applied as a follow camera, so its id can be resident
            // and still "differ": the supermarket's airlock cutscene
            // (AREA 231 record 1) ends on camera 4380, a fixed shot OUTSIDE
            // the building, `playerCamId` still holds its 4379, and forcing
            // `followCam` for the first-person camera would make the next
            // frame read 4380 as newly named - clearing this flag and
            // loading 4380's absolute eye as offsets: the camera still and
            // outside the supermarket, the log's `AIM reached - cameraLive
            // 0`. The harness cannot show it: it names only camera 0,
            // already applied. Only a camera a script names AFTER
            // `shoot.begin` may take the view.
            if (const omk::WorldCamera* rc = session.cameraTarget())
                playerCamId = rc->id;
            front.setRelativeMouse(true);
            std::printf("frame %ld: shoot camera - mode %d, eye %.1f above the "
                        "pelvis (%s), aim 20 m ahead\n", frameNo,
                        omk::ShootMode::kCameraMode,
                        double(shootEyeSet ? shootEyeLift : player->shootEyeLift()),
                        shootEyeSet ? "--shoot-eye"
                                    : "sub_414520 case 4: 0.7 * the model's extent, if a Tete node");
            omk::event("shoot.camera", {{"frame", frameNo},
                                        {"lift", double(shootEyeSet ? shootEyeLift
                                                                    : player->shootEyeLift())}});
        }
        if (!shootMode) {
            shootCameraLive = false;
            front.setRelativeMouse(false);
            omk::shootMoveLeave(shootMover);          // `sub_47CE70`
            hudWalk.reset();                          // the HUD screen closes
            // THE FOLLOW CAMERA IS OWED ITS OFFSETS BACK. The mode wrote
            // preset row 4's (the eye ON him) into the controller, and the
            // follow camera re-applies a world camera's offsets only when
            // the script names a DIFFERENT one - and the supermarket's
            // ending names camera 0, the one already applied before the
            // phase, so the eye would stay inside him: a weird camera and
            // a body that looks gone. `Shoot_Leave`
            // requests no camera; the script's next `camera.set` is what
            // brings the view back, and forgetting which one was applied
            // is what lets it.
            playerCamId = -2;
        }
        // ---- `Shoot_Enter` 1, 2 and 9, for the SHOT (`actor/shootfire.h`)
        //
        // The 100 records are ZEROED - so the weapon starts UP - the
        // player's gets `+188 = -1` and `+160 |= 2`, and step 9 hands
        // `Shoot_InitWeapon` the object in his hand: event 46 property 3
        // is its KIND, and the kind is the key into the PLAYER's table.
        if (shootMode) {
            // `sub_44CD90(0)` at 0x4222F6: the world-hit callback back to
            // the null one - an Astaroth setup is what installs it
            astaroth.callbackArmed = false;
            // ...and THE 100 RECORDS ZEROED (`Shoot_Enter`): every gunman's
            // record goes, so the script's `shoot.actor.enter` builds each
            // afresh - his entry, his action, a boss's setup. Kept, a shoot
            // phase RESTARTED after the player's death would run on the old
            // records: Astaroth never set up again, his souls' callback
            // left disarmed by the line above, and shooting them doing
            // nothing. The actor-side clip state goes with them.
            shootBrains.clear();
            astarothActors.clear();
            gandharActors.clear();
            gun.clips.clear();
            gun.anims.clear();
            gun.curType.clear();
            gun.curSlot.clear();
            gun.actSerialSeen.clear();
            gunEntryPending.clear();
            gun.standDown.clear();
            gunCellSeeded.clear();
            playerShootRec = omk::ShootRecord{};
            playerShootRec.node = -1;
            playerShootRec.flags |= 2u;
            // `Shoot_Enter` step 6's own read: event 44 property 7, the
            // player's CHARACTER TYPE. It picks the HUD screen (33 for the
            // Mecagarde, 34 for anyone else) and, in `sub_47CC70` below,
            // the mover's three sounds and its pitch flag. Every value but 5
            // gives 34, so a wrong type can still show the right screen.
            {
                std::int32_t ctype = 0;
                omk::readActorProperty(
                    state.raw().subspan(
                        static_cast<std::size_t>(omk::GameState::kPlayerRecord),
                        static_cast<std::size_t>(omk::GameState::kPlayerRecordSize)),
                    7, ctype);
                session.shootModeMutable().setPlayerType(static_cast<int>(ctype));
                playerShootRec.type = static_cast<std::uint32_t>(ctype);
                std::printf("frame %ld: SHOOT TYPE - property 7 = %d -> HUD screen %d\n",
                            frameNo, int(ctype), session.shootMode().hudScreen());
            }
            // `sub_422540(player)`, `Shoot_Enter`'s own call: his property
            // 1 into +92 - the health `Shoot_SyncHudHealth` hands the HUD,
            // a 0 rewritten to 10 - and `Hud_Refresh`'s
            // `sub_446C40(0, 22)` / `(1, 22)`, the gauge's sparks seeded
            {
                std::int32_t hp = 0;
                omk::readActorProperty(
                    state.raw().subspan(
                        static_cast<std::size_t>(omk::GameState::kPlayerRecord),
                        static_cast<std::size_t>(omk::GameState::kPlayerRecordSize)),
                    1, hp);
                harnessShootHealth(hp);
                playerShootRec.health = hp != 0 ? static_cast<int>(hp) : 10;
                hudHealth = playerShootRec.health;   // `Shoot_SyncHudHealth`, `dword_90E100`
                std::printf("frame %ld: SHOOT HEALTH (sub_422540) - property 1 = %d "
                            "-> record +92 = %d\n", frameNo, int(hp), playerShootRec.health);
                hudBar.refresh(0, 22, fb.w);
                hudBar.refresh(1, 22, fb.w);
            }
            // THE RADAR (`ui/radar.h`): `Map2D_Load`'s tail ran when the
            // area loaded - its +106 with ".MPT", rewritten to ".WRE" and
            // matched against nine names - and screen 34's open callback
            // 0x42E3A0 enables it. Loaded here, at the one place anything
            // reads it; the engine's clears the flag on every area load.
            {
                const std::string& mp = session.mapName();
                radar.load(fs, mp.empty() ? std::string() : mp + ".MPT");
                // ...and the HUD's open callback: the ROBOT's (0x42E3A0)
                // turns the switch on itself; the human's (0x42E4A0)
                // leaves it to the scripts' op 146
                if (session.shootMode().hudScreen() == 33) {
                    session.setRadarOn(true);
                    radar.openMeca();
                    // 0x42E3A0 also zeroes the log's ring - not its index
                    hudEventRing.fill(0);
                    // ...and `sub_4778E0("MECA.CTL")`: the figure item
                    // 0x4C41D8 turns (`0x42E600`)
                    if (uiCharacterKey != playerModel + "/MECA")
                        poseUiCharacter("MECA", "shoot hud 33");
                } else {
                    radar.openHuman();
                }
                // ...and the MAP2D grid of the same name (`Map2D_Load`),
                // whose floors the NOISE reads (`sub_4246E0`)
                shootMap = omk::Map2d{};
                shootField = omk::ShootField{};   // its field belongs to the old grid
                shootMapLoaded = mp;
                if (!mp.empty() && shootMap.load(fs.read("MAP2D/" + mp + ".MPT")))
                    std::printf("frame %ld: MAP2D %s.MPT - %zu floors, cell %u\n", frameNo,
                                mp.c_str(), shootMap.floors().size(), static_cast<unsigned>(shootMap.scale()));
                // ...AND `Shoot_Enter`'S LAST CALL, `Shoot_TickPlayer(player)`:
                // the player's record thinks ONCE, here, before any gunman's
                // brain runs. The per-frame think above ran before this frame's
                // entry and found shoot mode still off, and the record was just
                // zeroed - so without this the gunmen's first grid sight walked
                // from cell (0,0): the supermarket's robber 77 read CLEAR at frame
                // 394 from a cell the player was never on.
                //
                // NOT the per-frame think's point. That one reads the root
                // mesh as the CONTROLLER last drew it (`playerMeshAt`), and a
                // phase begun at the end of a scene program has not been drawn
                // by the controller since before the program: the intro drew
                // his body as a staged actor, so on this frame `playerMeshAt`
                // still held his street-start spot (13058, 1089) - a counter
                // cell `Shoot_Think` refuses - and the record stayed (0,0).
                // The hand-back at the program's end has already put the
                // CONTROLLER where the body stood, so its x and z are the true
                // ones; the height is the pelvis, `pos - cameraLift`, because
                // at the feet the supermarket's player stands on his grid's
                // upper bound and `floorAt` finds nothing. LABELLED: the engine
                // has one body and reads its node.
                if (shootMap.valid() && player) {
                    const float ep[3] = {player->pos()[0],
                                         player->pos()[1] - player->cameraLift(),
                                         player->pos()[2]};
                    const bool took = omk::shootThink(playerShootRec, shootMap, ep, 0, -1);
                    playerShootRec.flags &= ~0x1000u;
                    std::printf("frame %ld: Shoot_Enter's own Shoot_TickPlayer - the player's "
                                "record at entry: floor %d, cell (%d,%d)%s\n", frameNo,
                                static_cast<signed char>(playerShootRec.node & 0xFF),
                                playerShootRec.destX, playerShootRec.destZ,
                                took ? "" : " (Shoot_Think refused the cell)");
                }
                if (radar.loaded())
                    std::printf("frame %ld: RADAR - AREA +106 '%s' -> %s, height %.2f, "
                                "%d vertices, %d edges\n", frameNo, mp.c_str(),
                                radar.file().c_str(), double(radar.height()),
                                radar.wire().vertices(), radar.wire().edges());
                else
                    std::printf("frame %ld: RADAR - AREA +106 '%s' -> none: not one of "
                                "0x42EE70's nine names, so the item stays hidden\n",
                                frameNo, mp.c_str());
            }
            shotLatch = omk::ShotLatch{};
            shootAim = omk::ShootAim{};
            // `sub_47CC70`, `Shoot_Enter`'s own call: the mover's block
            // zeroed and its three speeds from property 3 - SPEED, the
            // player record's +158 - through the table at 0x004CF7D0; its
            // period is `sub_45AC80` of group 200's default entry, the
            // stance clip's length (only the bob reads it, not modelled)
            {
                std::int32_t playerSpeed = 0;
                omk::readActorProperty(
                    state.raw().subspan(
                        static_cast<std::size_t>(omk::GameState::kPlayerRecord),
                        static_cast<std::size_t>(omk::GameState::kPlayerRecordSize)),
                    3, playerSpeed);
                float period = 0.0f;
                if (player)
                    if (const omk::NodeTracks* st =
                            player->clipTracks(player->groupDefaultClip(200)))
                        period = static_cast<float>(st->frames);
                // ...and its three SOUND ids and flag 0x1000 off the
                // player's character type (property 7), the same test that
                // picked the HUD screen above.
                // ...and the JUMP's impulse, property 36 slot 3 x 0.39
                // (`shootJump`, 0x0047CD3C)
                std::int32_t jump3 = 0;
                omk::readProperty36Slot(
                    state.raw().subspan(
                        static_cast<std::size_t>(omk::GameState::kPlayerRecord),
                        static_cast<std::size_t>(omk::GameState::kPlayerRecordSize)),
                    3, jump3);
                shootBob = 0.0f;   // group 200 entered by a plain cut: the node re-seated
                omk::shootMoveInit(shootMover, playerSpeed, period,
                                   session.shootMode().playerType(), jump3);
                shootMoveFrames = 0;
                std::printf("frame %ld: SHOOT MOVER (sub_47CC70) - Speed %d -> row %d: "
                            "top %.3f, accel %.4f, brake %.3f a frame, period %.0f, "
                            "jump %.2f (property 36[3] %d); "
                            "type %d -> hurt sound %d, steps %d/%d%s\n",
                            frameNo, int(playerSpeed), shootMover.row, double(shootMover.top),
                            double(shootMover.accel), double(shootMover.brake),
                            double(period), double(shootMover.impulse), int(jump3),
                            session.shootMode().playerType(),
                            shootMover.hurtSound, shootMover.stepLeft,
                            shootMover.stepRight,
                            omk::shootMovePitches(shootMover)
                                ? "" : " - a Mecagarde: HE CANNOT PITCH");
            }
            // `Shoot_InitWeapon`, step 9 (`PlayState::shootInitWeapon`,
            // which `shoot.player.resume` calls too): the row and the
            // magazine; `objs`/`known` are kept for the gun's stem below
            // ...after `Shoot_Enter`'s own EVENT 48: op 80 asked it to
            // LOAD, so it hands back the slot the operand named and ARMS
            // the cycle - without it the first `MDGUN` would only arm
            // (`ShootMode::changeWeapon`)
            //
            // ...and ALL of it behind `if (u32(player, 44))` (05_sys.c 3474):
            // actor +44 is his `Maing` node (`Actor_LoadModel`), and a body
            // with no left hand - the Mecagarde's MCG_FN - takes no weapon
            // from list 0 at all: his record keeps no row, the trigger goes
            // straight to the request (`Meca.CTL` group 200's +12 is 0), and
            // `add_Fire` fires his `Tire` marker (`addFireSlots`).
            const bool hasHand = playerHasHand();
            int obj = -1, kind = -1, type = 0;
            if (hasHand) {
                session.changeWeapon();
                shootInitWeapon(obj, kind, type);
            } else {
                playerShootRec.weapon = nullptr;
                hudAmmo = -1;
                int tire[4];
                omk::astarothTireSlots(playerBody.meshes, tire);
                std::printf("frame %ld: Shoot_Enter - NO HAND (actor +44 'Maing' absent): no "
                            "event 48, no weapon row; his built-in weapon is %d Tire "
                            "marker(s)\n", frameNo,
                            int(tire[0] >= 0) + int(tire[1] >= 0) + int(tire[2] >= 0) +
                                int(tire[3] >= 0));
                playerSlotTimer = {0.0f, 0.0f, 0.0f, 0.0f};
            }
            const auto& objs = voiceLib.objects();
            const bool known = obj >= 0 && static_cast<std::size_t>(obj) < objs.size();
            // `Shoot_Enter` loads `scptdata\shoot2.sfx` and hands it to
            // `sub_44EDF0`, whose section A is the shot sprites
            if (!shootSfx.valid && shootSfx.shotSprites.empty())
                shootSfx = omk::readSfx(fs.read("SCPTDATA/shoot2.sfx"));
            // ...and `Game_Start("shoot2.scx")`, the library the shot's
            // sounds resolve in: loaded on every entry and released on the
            // way out, as the engine puts `aventure.scx` back - kept, it
            // was 4 MB for the rest of the run (`loadLibrary`)
            if (!shootRt) loadLibrary(shootRt, "SCPTDATA/shoot2.scx");
            shotGunStem = known ? objs[static_cast<std::size_t>(obj)].stem : std::string();
            if (!shotGunStem.empty()) {
                const GunFacts& gf = gunFactsFor(shotGunStem);
                const omk::FxShotSprite* sp = shootSfx.shotSprite(gf.root);
                std::printf("frame %ld: the gun %s - root '%s', tir %s (local %.1f %.1f "
                            "%.1f), shot sprite %s (grow %.0f, wind-up %.0f), %zu in "
                            "shoot2.sfx\n", frameNo, shotGunStem.c_str(), gf.root.c_str(),
                            gf.ok ? "found" : "MISSING", double(gf.tirLocal[0]),
                            double(gf.tirLocal[1]), double(gf.tirLocal[2]),
                            sp ? "found" : "none", sp ? double(sp->grow) : 0.0,
                            sp ? double(sp->windUp) : 0.0, shootSfx.shotSprites.size());
            }
            hudWalk = std::make_unique<omk::UiWalk>(uiWidgets);
            if (!hudWalk->open(session.shootMode().hudScreen())) hudWalk.reset();
            hudTold.clear();
            if (const omk::ShootWeaponRow* w = playerShootRec.weapon)
                std::printf("frame %ld: Shoot_InitWeapon - object %d kind %d -> type %d: "
                            "rate %.0f frames, speed %.1f, damage %d, magazine %d\n", frameNo,
                            obj, kind, type, double(w->rate), double(w->speed),
                            w->damage, w->ammoIndex);
            else
                std::printf("frame %ld: Shoot_InitWeapon - object %d kind %d -> type %d: "
                            "NO ROW, so the gate will never fire\n", frameNo, obj, kind, type);
        } else {
            playerShootRec.weapon = nullptr;
            shotLatch = omk::ShotLatch{};
        }
        std::printf("frame %ld: SHOOT MODE %s - weapon slot %d (object %d), "
                    "HUD screen %d, library %s, ACTOR_STATE %d, scheme %d\n",
                    frameNo, shootMode ? "ENTER (Shoot_Enter)" : "LEAVE (Shoot_Leave)",
                    session.shootMode().weaponSlot(),
                    session.shootMode().weaponObject(),
                    session.shootMode().hudScreen(),
                    session.shootMode().library(),
                    player ? static_cast<int>(player->state()) : -1,
                    in.group());
    }
}


// `shoot.player.resume` - the bank, the HUD, the scheme and the brains back (from `modesShoot`)
void PlayState::modesShootResume(omk::Input& in) {
    auto& session = *session_;
    if (session.shootMode().resumes() != shootResumesSeen) {
        shootResumesSeen = session.shootMode().resumes();
        if (shootMode && player) {
            player->enterShootMode();
            hudWalk = std::make_unique<omk::UiWalk>(uiWidgets);
            if (!hudWalk->open(session.shootMode().hudScreen())) hudWalk.reset();
            hudTold.clear();
            if (session.shootMode().hudScreen() == 34) {   // `Hud_Refresh` on 34 only
                hudBar.refresh(0, 22, fb.w);
                hudBar.refresh(1, 22, fb.w);
            }
            const float eye[3] = {0.0f, 0.0f, 0.0f};
            const float at[3]  = {0.0f, 0.0f, 787.4016f};
            player->setCameraOffsets(eye, at, 75.0f);
            shootCameraLive = true;
            shootPitch = 0.0f;
            if (const omk::WorldCamera* rc = session.cameraTarget())
                playerCamId = rc->id;
            front.setRelativeMouse(true);
            {
                std::int32_t playerSpeed = 0;
                omk::readActorProperty(
                    state.raw().subspan(
                        static_cast<std::size_t>(omk::GameState::kPlayerRecord),
                        static_cast<std::size_t>(omk::GameState::kPlayerRecordSize)),
                    3, playerSpeed);
                float period = 0.0f;
                if (const omk::NodeTracks* st =
                        player->clipTracks(player->groupDefaultClip(200)))
                    period = static_cast<float>(st->frames);
                std::int32_t jump3 = 0;
                omk::readProperty36Slot(
                    state.raw().subspan(
                        static_cast<std::size_t>(omk::GameState::kPlayerRecord),
                        static_cast<std::size_t>(omk::GameState::kPlayerRecordSize)),
                    3, jump3);
                shootBob = 0.0f;   // group 200 entered by a plain cut: the node re-seated
                omk::shootMoveInit(shootMover, playerSpeed, period,
                                   session.shootMode().playerType(), jump3);
                shootMoveFrames = 0;
            }
            session.changeWeapon();       // event 48, as op 117 armed it
            int obj = -1, kind = -1, type = 0;
            shootInitWeapon(obj, kind, type);
            in.installScheme(omk::ShootMode::kInputScheme);
            std::printf("frame %ld: shoot.player.resume - ACTOR_STATE %d, group 200, HUD "
                        "screen %d, camera mode %d, weapon type %d (%s), scheme %d, the "
                        "gunmen's brains ON\n", frameNo, static_cast<int>(player->state()),
                        session.shootMode().hudScreen(), omk::ShootMode::kCameraMode, type,
                        playerShootRec.weapon ? "a row" : "NO ROW", in.group());
            omk::event("shoot.resume", {{"frame", frameNo}, {"type", type},
                                        {"row", playerShootRec.weapon ? 1 : 0}});
        }
    }
}


// A CONVERSATION opened or closed - the player into and out of dialogue mode (from `modesShoot`)
void PlayState::modesDialogEnterLeave() {
    auto& session = *session_;
    if (session.dialogOpen() != dialogMode) {
        dialogMode = session.dialogOpen();
        if (player) {
            if (dialogMode) player->enterDialogueMode();
            else            player->leaveDialogueMode();
        }
        std::printf("frame %ld: dialogue mode %s - bank group %d, ACTOR_STATE %d\n",
                    frameNo,
                    dialogMode ? "ENTER (Actor_EnterDialogueMode)"
                               : "LEAVE (Actor_LeaveDialogueMode)",
                    dialogMode ? 400 : 100,
                    player ? static_cast<int>(player->state()) : -1);
        // ...AND A CONVERSATION HELD UNDER A SCREEN CLOSES IT.
        //
        // `Actor_LeaveDialogueMode` (0x00468E80):
        //
        //     if (actor[101] == 17) { actor[102] = 1; UI_CloseAllScreens(); }
        //
        // 17 is what `Actor_EnterDialogueMode` writes from 9, and 9 is
        // what `UI_LoadScreen` writes for every screen whose record lacks
        // `0x40000` - all but PAUSE GAME and the two SHOOT screens. So a
        // conversation that began while such a screen was up closes every
        // screen when it ends. This is what ends the sneak CALL: all ten
        // `ui.open 0` sites run `dialog.start` over the device (the two
        // `media.play 534` ones too, one instruction later).
        //
        // The port does not hold the player in state 9 under a screen
        // (`ActorState::UiHeld` is modelled and nothing drives it -
        // `engine/README.md`), so the 17 is read off the screen itself:
        // a walk up, on a screen that hides the world, when the
        // conversation began.
        if (dialogMode) {
            dialogFromUi = walk && !walk->closed() && openScreen >= 0 &&
                           !uiWidgets.worldBehind(openScreen);
        } else if (dialogFromUi) {
            dialogFromUi = false;
            closeAllScreens("Actor_LeaveDialogueMode from ACTOR_STATE 17");
        }
    }
}


// THE OPEN SCREEN, walked: what was typed into the field, then the input word (from `modesShoot`)
void PlayState::modesScreenWalk(omk::Input& in, omk::OptionsMenu& optMenu, omk::Inventory& inv) {
    auto& session = *session_;
    if (walk) {
        // What the person typed goes to the field before the navigation
        // bits, because `Confirmer` opens by testing the field's cursor
        // and writes nothing when it is empty (docs/UI.md) - so a confirm
        // in the same frame as the last letter must see the letter.
        // ...and the field may CONSUME the frame. `Ui_DispatchInput`
        // returns at the first hook that answers 1, so a key that is both
        // a character and a bit - RETURN is 13 and confirm - must not do
        // both. Without this gate ENTER moved the focus to the buttons
        // and then confirmed one of them in the same press, which starts
        // a game the player never asked for.
#if defined(OMK_SYSTEM_KEYBOARD)
        // THE NAME FIELD ON A VITA OR A SWITCH, which have no keyboard: the system's
        // on-screen one opens when the focus lands on the field - once per
        // arrival, so a cancel does not reopen it every frame; move off the
        // field and back to type again - and its answer goes in through
        // the field's own character channel: a BACKSPACE for every
        // character already there, the new name, and RETURN, which moves
        // the focus to the buttons exactly as a typed RETURN does. The
        // field stays the engine's; only the keys are the console's.
        {
            static bool imeOpenedHere = false;
            const bool onField = walk->nameFieldFocused();
            if (onField && !imeOpenedHere) {
                imeOpenedHere = true;
                std::string typed;
                if (OMK_SYSTEM_KEYBOARD("Nom", walk->name(), walk->nameMaxLength(), typed)) {
                    host.text = std::string(walk->name().size(), '\b') + typed + "\r";
                    std::printf("name field: the system keyboard gave \"%s\"\n", typed.c_str());
                } else {
                    std::printf("name field: the system keyboard was cancelled\n");
                }
            }
            if (!onField) imeOpenedHere = false;
        }
#endif
        const bool ate = !host.text.empty() && walk->typeName(host.text);
        // A KEY ALREADY DOWN WHEN THE SCREEN OPENED IS NOT A PRESS.
        //
        // `Ui_BeginScreen` installs the 0x203F repeat mask and
        // `Game_Frame` edge-filters against it, so the interface sees
        // EDGES. The action button that activates a save point is still
        // held on the frame `ui.open 30` puts the screen up, and without
        // this it is read again as that screen's confirm - so the save
        // menu would open and descend into the slot list in one press.
        // The bits are swallowed until they are RELEASED.
        // ---- THE HINT SHOP'S TWO INPUTS, before anything is pressed ----
        //
        // `sub_4AE120` reads both at BUILD time, and a build happens
        // inside a confirm - so they have to be in the walk's hands
        // before the press, not beside the drawing below.
        //
        // The PRICE is `Game_HandleEvent(42)` and is two steps:
        // `Message_RunHandlers(25, area, -1)` - which runs inline and
        // lets the world set the number - and then `Var_Get(GLOBAL+72)`.
        // Broadcast once per open rather than once per build, which is
        // the same value either way: the only message-25 handler in the
        // shipped data is `IAM\GLOBAL`'s `set.var.i8 198, 3`.
        //
        // The ROW COUNT is the list's `+24`, `sub_42ADD0`'s event 29 on
        // OBJECT LIST 2 - the memo journal, the same list the sneak's
        // `Memoire` page binds. It cannot change while the screen is up,
        // so it is read straight out of the DB.
        if (openScreen == omk::screen::SaveGame) {
            static int hintTold = -1;
            const int priceVar = omk::globalHintPriceVar(globalFile);
            session.postMessage(25, -1);
            walk->setHintPrice(state.var(priceVar));
            const int rows = static_cast<int>(
                omk::objectList(state, omk::ObjectList::Memos).size());
            walk->setHintRows(rows);
            if (hintTold != walk->hintPrice() * 1000 + rows) {
                hintTold = walk->hintPrice() * 1000 + rows;
                std::printf("indices: variable %d = %d anneaux, object list 2 "
                            "holds %d hint%s\n", priceVar, walk->hintPrice(),
                            rows, rows == 1 ? "" : "s");
            }
        }
        std::uint32_t uiBits = bits;
        // ---- "ACTION / UTILISER" IS NOT THE SAME BIT IN EVERY GROUP ---
        //
        // The interface reads slot 4 (`kUiConfirm`, 0x10) as confirm, and
        // in *Aventure* slot 4 IS `Action / Utiliser`. In *Tirer* it is
        // **`Tir`**, and `Action / Utiliser` has moved to slot 8 (0x100).
        // So while the shoot scheme is installed the raw word confirms a
        // menu when you pull the TRIGGER and does nothing when you press
        // ENTER - as in the pause screen after the supermarket cutscene
        // (`todo/omk-play.md` 97f).
        //
        // Normalised here, at the one boundary the interface reads,
        // rather than in eleven call sites: the group's own
        // `Action / Utiliser` becomes the confirm the UI expects, and the
        // trigger is taken out of the UI's word entirely.
        //
        // A RECONSTRUCTION, and labelled as one. Nothing traced says the
        // engine re-maps anything - no screen open installs a scheme, and
        // its UI reads the same raw word - so on the face of it the
        // original would collide the same way. The reader says it does
        // not: the click shoots and ENTER validates. Their testimony about
        // the game outranks a reading that only shows nobody has found
        // the mechanism yet.
        // ---- AND *COMBAT* BINDS NO `Action / Utiliser` AT ALL -------
        //
        // The same fault as the shoot one below, one group over and a
        // degree worse. In *Combat* slot 4 is **`Coup de poing 1`** (key
        // 16, Q), so a punch confirms a menu; and unlike *Tirer*, which
        // merely MOVES `Action / Utiliser` to slot 8, *Combat* binds it
        // nowhere - slots 8, 9, 12 and 13 are all empty. So ENTER reaches
        // no bit whatever and the interface can never see a confirm. A
        // reader, with the pause screen up during a fight: *"the pause
        // menu doesn't work in fight mode (opens, but pressing enter does
        // nothing)"*.
        //
        // There is nothing to promote, so the confirm is taken from the
        // key *Aventure* binds to `Action / Utiliser` - read from the
        // table, not hard-coded, so a rebind still follows it - and
        // edge-filtered here, because it is not coming through
        // `Input::frame`'s own mask.
        //
        // A RECONSTRUCTION and labelled as one, on the same footing as
        // the shoot arm below: nothing traced says the engine re-maps
        // anything, and testimony of the original that ENTER validates
        // outranks a reading that only shows nobody has found the
        // mechanism (`todo/fight-mode.md` 15.9).
        if (fightRun.active) {
            uiBits &= ~0x10u;                  // slot 4: `Coup de poing 1`
            const int k = in.schemes().code(0, 4, omk::Device::Keyboard);
            const bool down = k > 0 && devices.holds(omk::Device::Keyboard, k);
            static bool advConfirmWasDown = false;
            if (down && !advConfirmWasDown) uiBits |= omk::kUiConfirm;
            advConfirmWasDown = down;
        }
        if (shootMode) {
            // ORDER MATTERS: OR-ing the confirm in and then AND-ing the
            // same bit back out on the next line lets `0100` come through
            // as `0100`, and NEITHER the click nor ENTER does anything.
            // Read the action first, clear the trigger, then set the
            // confirm.
            const bool action = (uiBits & 0x100u) != 0;   // slot 8
            uiBits &= ~0x10u;                             // slot 4: Tir
            if (action) uiBits |= omk::kUiConfirm;
        }
        if (screenOpenBits & uiBits) {
            screenOpenBits &= uiBits;    // still down: keep swallowing
            uiBits = 0;
        } else {
            screenOpenBits = 0;
        }
        // ...AND A PANEL CAN OPT OUT OF INPUT ALTOGETHER. `panel+72 & 8`,
        // which `Ui_ScreenInput` tests before it dispatches anything, and
        // the VIDEOPHONE's panel is the one in the tree that sets it. So
        // a sneak CALL swallows nothing: every press goes past the device
        // to the conversation running over it.
        if (!walk->takesInput()) uiBits = 0;
        // ---- SCREEN 35 UNDER THE START MENU (`todo/options-menu.md`) ----
        //
        // Screen 29's open callback `UI_LoadScreen(35, -1, -1)`s it, so the
        // options are RESIDENT for as long as the menu is up: opened here
        // once per walk of 29, with param 1, its rows read back from the
        // live settings. `Options` descends into panel 0x004CF420, whose
        // enter hook 0x0047BB40 FOCUSES 35 - input goes to it from then
        // until its root's BACK or `Retour` focuses 29 again, leaving the
        // menu on that panel (one more BACK returns to the four buttons).
        // ...and UNDER THE SNEAK (param 0, `todo/sneak.md` 5c): its open
        // loads 35 hidden; the Options tab's builder 0x0049D8F0 SHOWS it,
        // the tab's hook 0x0049D960 focuses it on LEFT / RIGHT.
        const bool optHost = (openScreen == omk::screen::StartMenu || openScreen == omk::screen::Sneak) && uiWidgets.valid();
        if (optHost && optWalkSeen != walk.get()) {
            optWalkSeen = walk.get();
            optMenu.open(openScreen == omk::screen::StartMenu ? 1 : 0, settings.v);
            std::vector<std::string> modes;
            int cur = front.displayModes(dispW, dispH, modes);
            // a device with a size of its own (the Switch): `Auto` first -
            // the device's size, docked or not (`[OMK] resolution`)
            if (const std::string a = front.deviceDisplayLabel(); !a.empty()) {
                modes.insert(modes.begin(), a);
                cur = displayAuto ? 0 : cur + 1;
            }
            optMenu.setDevices(2, modes, cur);
            // row 8's drivers: the GPU backend running, then string 68,
            // "Rendu logiciel", which `0x00493380` draws for the last one
            std::vector<std::string> drivers;
            if (!gpuDriverRow(drivers) && glRen)
                drivers.push_back(std::string("OpenGL - ") + glRen->name());
            drivers.push_back(optMenu.str(68));
            optMenu.setDevices(8, drivers, (vkRen || glRen) ? gpuDriverCur : static_cast<int>(drivers.size()) - 1);
            omkOptionsOpen();   // OMK's pages: this run's values, the renderer's reach
            optEntered = false;
            if (optSndMove.empty() && optSndConfirm.empty()) {
                optSndMove    = loadSlot(35, omk::UiWidgets::kSoundMove);
                optSndConfirm = loadSlot(35, omk::UiWidgets::kSoundConfirm);
                optSndBack    = loadSlot(35, omk::UiWidgets::kSoundBack);
            }
        }
        const bool optOnSneakTab = optHost && openScreen == omk::screen::Sneak &&
            walk->panel() && walk->panel()->addr == omk::kPanelSneakOptions;
        if (uiBits && optOnSneakTab && !optMenu.focused() && (uiBits & (omk::kUiLeft | omk::kUiRight))) {
            optMenu.focus();
            blip(sndMove);
            std::printf("frame %ld: options: screen 35 focused from the sneak's "
                        "Options tab (hook 0x0049D960), page %d\n", frameNo, optMenu.page());
            uiBits = 0;
        }
        const bool optActive = optHost && optMenu.focused();
        modesOptionsInput(uiBits, optActive, ate, optMenu);
        modesOptionsHost(optHost, optOnSneakTab, optMenu, in);
        // CLOSING THE SNEAK is not closing a script's screen, and the
        // difference is the whole reason `screenFromScript` exists.
        // `Ui_CloseSneakFamily`'s parameter-0 arm - the one that serves
        // SNEAK - closes screen 35, frees the three `.3DO` previews its
        // open loaded (`setek`, `anneau`, `imager`), raises event 26 and
        // falls into the generic close. No answer is posted anywhere,
        // because `sub_0046ADF0` opened it with a waiting context of -1:
        // nothing is parked on it. Handing `session.answerUi(-1)` to a
        // sneak close would release whatever script happened to be
        // suspended elsewhere.
        //
        // (`docs/UI.md` attributes that arm and the closing animation the
        // other way round - it reads the scene-freeing arm as VIDEOPHONE
        // and the oscillator refusal as SNEAK. The branch decides it:
        // parameter 0 is SNEAK and takes `loc_49B6A5`, the scene-freeing
        // one; the refusal is parameter 2's. Corrected there too.)
        // `dword_4C09B4`, taken before the walk is dropped.  `Charger`
        // does not load - it records a request and closes the screen, and
        // `sub_408410` consumes it at the top of the NEXT script pump.
        // Kept here and served below for the same reason: a load in the
        // middle of a screen's own dispatch would free the panel it is
        // standing in.
        if (const int req = walk->takePendingLoad(); req >= 0)
            pendingLoadSlot = req;
        // ...and the QUIT the pause screen's `Oui` asks for, taken here
        // for the same reason: `dword_4E6C9C` is a request the engine
        // serves at the top of the next `Script_Pump(1)`, not work the
        // callback does.
        if (walk->takeQuitRequest()) quitRequested = true;
        if (walk->takeExitRequest()) {
            exitProgram = true;
            std::printf("frame %ld: start menu: Quitter -> Oui - PostQuitMessage, "
                        "the program ends\n", frameNo);
        }
        // ...and the SAVE, which the callback performs itself rather than
        // deferring: `Game_WriteSave(slot)` right after the charge, and
        // then the screen closes. So this is served here and not at the
        // pump.
        // `Detruire`'s confirm: `SaveDir_ClearSlot` (0x004090A0), which
        // is ONE zero byte over the slot's name. The day, the DB and the
        // picture stay on disk - an empty slot is an empty NAME and
        // nothing else (GAME_STATE 8b).
        if (const int slot = walk->takePendingClear(); slot >= 0) {
            auto file = omk::readSaveFile(savesPath, dataRoot + "/IAM/GAMES");
            if (omk::clearSaveSlot(file, slot) &&
                omk::writeSaveFile(savesPath, file)) {
                std::printf("detruire: slot %d cleared\n", slot);
                loadPanelState = omk::buildLoadPanel(
                    omk::saveDirectory(loadPanelState.path, uiWidgets));
            } else {
                std::fprintf(stderr, "detruire: slot %d not cleared\n", slot);
            }
        }
        // ...and the start menu's OVERWRITE `Oui`: `SaveDir_Delete`
        // (0x00409100), every slot of the typed profile emptied by its one
        // name byte, the file written back - before the new game the same
        // callback answers for starts.
        if (const std::string prof = walk->takePendingDeleteProfile(); !prof.empty()) {
            auto file = omk::readSaveFile(savesPath, dataRoot + "/IAM/GAMES");
            const int n = file.size() >= omk::kSaveFileSize ? omk::deleteProfile(file, prof) : 0;
            if (n > 0 && omk::writeSaveFile(savesPath, file)) {
                std::printf("ecraser: profile '%s' deleted - %d slot(s) emptied\n", prof.c_str(), n);
                omk::event("save.delete_profile", {{"name", prof}, {"slots", n}});
                const std::string games = omk::saveFileInUse(savesPath, dataRoot + "/IAM/GAMES");
                loadPanelState = omk::buildLoadPanel(omk::saveDirectory(games, uiWidgets));
                loadPanelState.path = games;
            } else {
                std::fprintf(stderr, "ecraser: profile '%s' not deleted (%d slots)\n", prof.c_str(), n);
            }
        }
        // ---- `Acheter`'s PAYMENT, carried out where the channel is ----
        //
        // `Game_HandleEvent(38, {price})` with object list 2 open is not
        // a purchase at all - it is `u16(player + 174) -= price`, with a
        // refusal when there is not enough. The walk did the test and the
        // arithmetic on its own copy; the DB is written here, the way
        // every other channel action in this file is.
        if (const int paid = walk->takeHintPurchase(); paid > 0) {
            state.setRings(std::max(0, state.rings() - paid));
            std::printf("indices: paid %d anneaux, %d left on the player "
                        "record's +174\n", paid, state.rings());
        }
        // ---- THE SLIDER'S TRAVEL --------------------------------
        //
        // `sub_40E630(row)` then `sub_452570(&point)`, and the pair is
        // three things the walk cannot do. `sub_40E630` counts ENABLED
        // destinations to the row, and when the record's `+2` AREA is not
        // the resident one it frees both slots' contexts, `Area_Load`s
        // that area, re-attaches the player, rebinds his facing matrix
        // and raises event 9 - a SYNCHRONOUS load, the same shape the
        // save path takes here, not the staged `area.goto` transition.
        // Only then does it look for a position, and it looks in the
        // newly resident chunk's ADDRESS table for the entry whose `+14`
        // equals the record's own bit.
        //
        // `sub_452570`'s ARRIVE arm is what places him: the position,
        // velocities zeroed, the facing rebuilt from his own Euler (so
        // the address's heading is NOT used), `Walk_ProbeGround`,
        // ACTOR_STATE 1, camera mode 0 and `Screen_Fade(0)` - which is
        // `Screen_StartColorFade` mode 4 over 60 frames.
        //
        // Its OTHER arm, the one that runs when a slider POOL exists,
        // reserves a real slider and fades the other way instead. That is
        // the RIDE, and it is step 2 of `todo/slider.md`; what is here is
        // the arm the engine itself takes wherever there is no circuit.
        // ---- "Appel du slider" ----------------------------------
        //
        // 0x0049D400: `sub_452570` on the player's own position, and
        // `dword_6A17CC` untouched - a call with NO destination. The only
        // reset of that global is in the new-game path (`sub_49B400`),
        // so a destination chosen earlier would still be remembered by
        // the engine; the port keeps that faithfully rather than
        // clearing it here.
        if (walk->takeCallHere()) {
            float me[3] = {session.playerPos()[0], session.playerPos()[1],
                           session.playerPos()[2]};
            if (session.callSlider(me)) {
                sliderHold();                       // `sub_452570`: Screen_Fade(1), the hold
                walk->closeScreen();                // `screen[+8] = 3`
                std::printf("slider: Appel du slider - a slider is COMING "
                            "to %.0f %.0f %.0f, no destination\n",
                            me[0], me[1], me[2]);
            } else {
                sliderRefused();
            }
        }
        // ---- "Manuelle" -----------------------------------------
        //
        // 0x0049D4A0: `sub_457040(slider, player)` - ACTOR_STATE 7 and
        // `Slider_TickRide` takes the body. The flight model, from where
        // the vehicle stands.
        if (walk->takeManual() && boarded) {
            float at[3];
            if (session.sliders().calledAt(at)) {
                omk::SliderRide r;
                r.x = at[0]; r.y = at[1]; r.z = at[2];
                // `sub_457270`: `dword_8F5DD8 = atan2(dir.x, dir.z)
                // * 57.29... - -180.0` - the lane heading PLUS 180,
                // because the flight model moves by `x -= sin(yaw) *
                // v`. Without it forward thrust drove the slider
                // tail-first (drift audit M2: -481 along its nose).
                r.yaw = session.sliders().calledYaw() + 180.0;
                ride = r;
                session.sliders().setCalledManual();   // `sub_438200(slider, 1)`
                // `Slider_TickRide`: `Camera_Request(8, slider)` - a cut
                // (the ride branch draws it; the mode is what the stop's
                // camera 17 blends from)
                sliderCamRequest(8, 0.0f);
                std::printf("slider: Manuelle - `sub_457040`, the controls "
                            "are his\n");
            }
        }
        modesSliderTravel();
        modesSaveRequest();
        // The board's message oscillator, on the FRAME's milliseconds as
        // `sub_42B6D0` adds them: the line drops at 5000.
        if (openScreen == omk::screen::HighScore && highScore.messageLeftMs > 0.0)
            highScore.messageLeftMs -= frameSec * 1000.0;
        // OSCILLATOR 5, the delayed close (`UiWalk::startCloseTimer`):
        // ticked on the same milliseconds, and its expiry is the screen's
        // `+8 = 3`. Until then the screen is HELD - an answer already
        // written does not leave, because the parked script hears it only
        // at the close (`sub_466B60`'s event 5).
        {
            std::string who;
            if (const double ms = walk->takeCloseStarted(who); ms > 0.0)
                std::printf("frame %ld: screen %d - oscillator 5 started, %.0f ms (%s); "
                            "the screen takes no input until it closes\n", frameNo, openScreen,
                            ms, who.c_str());
        }
        if (walk->closing()) {
            if (walk->tickClose(frameSec * 1000.0)) {
                if (openScreen == omk::screen::HighScore)
                    std::printf("frame %ld: screen 36 - oscillator 5 expired, "
                                "screen +8 = 3: the board closes itself\n", frameNo);
                else
                    std::printf("frame %ld: screen %d - oscillator 5 expired, screen "
                                "+8 = 3: it closes itself, answer %d\n", frameNo, openScreen,
                                walk->answer());
            }
        }
        // OSCILLATOR 6, the terminal family's banner (`bannerRunning`):
        // the same clock, and its expiry only stops it - the body's text
        // hook then takes its next arm
        if (walk->tickBanner(frameSec * 1000.0))
            std::printf("frame %ld: screen %d - oscillator 6 expired: the banner "
                        "gives way\n", frameNo, openScreen);
        const bool screenLeaving = !walk->closing() && (walk->answer() >= 0 || walk->closed());
        // THE KEY THAT CLOSED THE SCREEN IS NOT THE WORLD'S ACTION.
        //
        // The mirror of the gate at the open. The world's action button
        // is HELD rather than edged - "spent until the bit goes up" - but
        // while a screen is up the world never reaches that gate, so
        // `actionSpent` is still false when the screen closes. The Enter
        // that pressed `Annuler` is then read as a fresh press on the
        // save point the player is standing on, and the menu reopens at
        // once. A reader met this here and had met it elsewhere in the
        // game: "it is like the enter pressed event continues to be
        // triggered while the button is not released".
        //
        // Spending it costs nothing when the key is already up: the gate
        // above clears `actionSpent` on the first frame the bit is not
        // held.
        if (screenLeaving || walk->answer() >= 0 || walk->closed())
            actionSpent = true;
        // THE PAUSE SCREEN CLOSES ON ITS OWN TERMS, and they are not
        // the sneak's. Its close callback (0x004ADEB0) clears the pause
        // flag, restores the sound volume it saved at the open, undoes
        // the four subsystem pauses and `Sleep`s 500 ms; it raises no
        // event 26 and frees no object list, because nothing was opened.
        // Sending it through the branch below would have raised the
        // sneak's close event and shut a list that was never open.
        modesScreenClosing(screenLeaving, inv);
        // ...AND THE SNEAK CALL'S CLOSE, 100 ms after it was asked for.
        //
        // `closeAllScreens` made the first attempt and
        // `Ui_CloseSneakFamily` refused it, starting oscillator 5 on the
        // screen: `sub_42B6A0` zeroes the elapsed time, sets flag bit 0,
        // stores the period 100 and the screen at `+0x18`;
        // `UI_TickScreens` hands `sub_42B6D0` each tick's milliseconds,
        // and at the period `sub_42B7E0` clears bit 0 and writes the
        // screen's `+8 = 3`. State 3 calls the close again the same tick,
        // and with `dword_670BF0` clear and the oscillator stopped it
        // sets `byte_90E155 = 1`, raises event 26 and closes. It is a
        // DELAY, not an animation: nothing draws from oscillator 5 on
        // this screen. (It is also the general delayed close - the high
        // score's 10000 ms above, Den's, Xachen's and the Gandhar door's.)
        if (callCloseLeftMs > 0.0 && walk && openScreen == omk::screen::Videophone) {
            callCloseLeftMs -= frameSec * 1000.0;
            if (callCloseLeftMs <= 0.0) {
                std::printf("frame %ld: screen %d VIDEOPHONE - oscillator 5 expired, "
                            "screen +8 = 3: Ui_CloseSneakFamily closes it (event %d, "
                            "object list %d)\n", frameNo, openScreen, omk::kEventSneakClose,
                            inv.openedList());
                inv.closeList();          // Game_RaiseEvent(26, 0)
                walk.reset();
                openScreen = -1;
                screenFromScript = true;
                callCloseLeftMs = 0.0;
                callWorldBack = false;
            }
        }
    }
}

// The input word handed to a hosted options page (from `modesScreenWalk`)
void PlayState::modesOptionsInput(std::uint32_t& uiBits, bool optActive, bool ate,
                                  omk::OptionsMenu& optMenu) {
    // A KEYBINDING ROW: oscillator 6's clock, and the latched row reading the
    // raw devices (`Opt_RowInput` case 3) - the pad under the ROW'S group, whose
    // layout is the one the code must mean. While either holds, the interface
    // takes no word at all.
    if (optActive) {
        optMenu.tick(frameSec * 1000.0);
        if (optMenu.listening() && (host.pad.buttons & omk::pad::Start)) {
            optMenu.cancelListen();
        } else if (optMenu.listening()) {
            omk::DeviceState raw = devices;
            raw.joystick.clear();
            omk::pad::toDevices(host.pad, raw, optMenu.listenGroup());
            optMenu.pollRebind(raw);
        }
        if (optMenu.listening() || optMenu.suspended()) uiBits = 0;
    }
    if (uiBits && optActive) {
        // `Ui_ScreenInput` on the FOCUSED screen, and its sound
        if (!ate) optMenu.press(uiBits);
        if (bits & omk::kUiConfirm)      blip(optSndConfirm);
        else if (bits & omk::kUiBack)    blip(optSndBack);
        else if (optMenu.moved())        blip(optSndMove);
        if (!optMenu.focused())
            std::printf("frame %ld: options: focus back to screen %d\n", frameNo, openScreen);
        // ...AND, UNDER THE START MENU, ON TO ITS FOUR BUTTONS. A
        // RECONSTRUCTION, labelled as one: read alone, the root's
        // `Retour` and BACK only focus 29 (`Opt_RowInput` case 6,
        // 0x00492AD0), and `UI_TickScreens` visits slot 0 - screen 29 -
        // before slot 1, so 29 cannot take the same key that frame.
        // That leaves the menu on the bare `Options` heading until a
        // second BACK, which the original does not need. An account
        // of the game outranks a reading that has found no
        // mechanism; the second BACK is sent here.
        if (!optMenu.focused() && openScreen == omk::screen::StartMenu &&
            walk->panel() && walk->panel()->addr == omk::kPanelOptionsHost) {
            walk->press(omk::kUiBack);
            std::printf("frame %ld: options: the start menu back on its buttons "
                        "(a second BACK - the reader's account, a reconstruction)\n", frameNo);
        }
        // `UI_CloseScreen(9)`: the device's own close, as TAB does it
        if (optMenu.takeHostClose()) walk->press(omk::kUiClose);
    } else if (uiBits) {
        const int wasSel = walk->selection(), wasList = walk->currentList();
        // THE SOUND IS NOT GATED ON IT, and that is read rather than
        // assumed: `Ui_ScreenInput` (0x0042A0F0) calls
        // `Ui_DispatchInput` and then `sub_482FE0(screen)`
        // UNCONDITIONALLY, so the slot is picked from the live input
        // word whatever the dispatch did. A frame the field ate still
        // clicks - RETURN in the name box plays the confirm sound and
        // presses nothing.
        if (!ate) walk->press(uiBits);
        // The MOVE sound fires when the selection actually MOVED, not
        // on every press: `Ui_MoveSelection` steps over unselectable
        // rows and a pinned list stops at its ends, so a key that
        // changes nothing must make no sound either.
        // One sound per press, chosen by the BIT, which is what
        // `sub_482FE0` does. The move is still gated on the selection
        // having actually moved - `Ui_MoveSelection` steps over
        // unselectable rows and a pinned list stops at its ends.
        // ...in `sub_482FE0`'s order - confirm, back, CLOSE (slot 3: only
        // the Gandhar door and the Den carry one), then a move - and none
        // at all while an examine page has set screen flag 0x20002000
        const auto slotSound = [&](const std::vector<float>& pcm, int slot) {
            blip(pcm);
            omk::event("ui.slot", {{"frame", frameNo}, {"screen", openScreen}, {"slot", slot}});
        };
        if (walk->slotSoundsMuted()) {
        } else if (bits & omk::kUiConfirm) slotSound(sndConfirm, omk::UiWidgets::kSoundConfirm);
        else if (bits & omk::kUiBack)    slotSound(sndBack, omk::UiWidgets::kSoundBack);
        else if (bits & omk::kUiClose)   slotSound(sndClose, omk::UiWidgets::kSoundClose);
        else if (walk->selection() != wasSel ||
                 walk->currentList() != wasList) slotSound(sndMove, omk::UiWidgets::kSoundMove);
    }
    // the sounds the screen's callbacks played by id this frame
    if (walk)
        for (const int id : walk->takeSounds()) uiPlayId(id);
}


// THE OPTIONS PAGE hosted by another screen: its walk moved with the selection (`sub_482FE0`) (from `modesScreenWalk`)
void PlayState::modesOptionsHost(bool optHost, bool optOnSneakTab, omk::OptionsMenu& optMenu,
                                 omk::Input& in) {
    auto& session = *session_;
    if (optHost) {
        const bool onPanel = openScreen == omk::screen::StartMenu && walk->panel() &&
                             walk->panel()->addr == omk::kPanelOptionsHost;
        // the sneak's tab LEFT: the leave hook 0x0049D940 hides 35
        if (openScreen == omk::screen::Sneak && !optOnSneakTab && optMenu.focused())
            optMenu.unfocus();
        if (onPanel && !optEntered) {
            optEntered = true;
            optMenu.focus();
            std::printf("frame %ld: options: screen 35 focused (panel 0x004CF420's "
                        "enter hook 0x0047BB40), page %d\n", frameNo, optMenu.page());
        }
        if (!onPanel) optEntered = false;
        // ---- WHAT THE APPLY HOOKS WROTE, reaching the viewer ----
        //
        // The engine's hooks write `byte_90E180` and every consumer
        // reads it when it next runs; here the block is `settings.v`
        // and the viewer's own copies are refreshed from it - unless a
        // flag on the command line holds one, which outranks the menu
        // the way it outranks the save.
        // `Input_InstallScheme` reads the block, so the tables follow it at
        // once; the live ones wait for the next install, as in the engine
        const std::vector<int> appliedItems = optMenu.takeApplied();
        if (!appliedItems.empty()) {
            const omk::SettingsBlock& b = optMenu.settings();
            in.setTables(b.keyboard, b.mouse, b.joystick);
        }
        if (optMenu.takeInstall()) in.installScheme(0);
        for (const int item : appliedItems) {
            settings.v = optMenu.settings();
            // a slot save writes the header too (`Game_WriteSave`'s
            // first copy), so it must carry what the menu changed
            if (saveSettings) saveSettings = settings.v;
            const omk::SettingsBlock& v = settings.v;
            switch (item) {
            case 2:
                if (!front.deviceDisplayLabel().empty()) {
                    // A DEVICE WITH ITS OWN SIZE (the Switch): the row is
                    // `[OMK] resolution` too - `Auto` (a label with no size,
                    // read as 0x0, `OptionsMenu`) follows the device, a size
                    // holds the frame; written to the config for the next
                    // start, which the save header cannot carry
                    const bool autoNow = v.screenX <= 0 || v.screenY <= 0;
                    int dw = v.screenX, dh = v.screenY;
                    if (autoNow && !front.deviceDisplay(dw, dh)) { dw = dispW; dh = dispH; }
                    displayAuto = autoNow;
                    displayAutoAsked = autoNow ? std::make_pair(dw, dh) : std::make_pair(0, 0);
                    settings.resolutionW = autoNow ? 0 : dw;
                    settings.resolutionH = autoNow ? 0 : dh;
                    const std::string val = autoNow ? std::string("auto")
                                                    : std::to_string(dw) + "x" + std::to_string(dh);
                    const bool ok = omk::writeOptionsFile(configFile, {{"omk", "resolution", val}});
                    std::printf("options: resolution %s - %s %s\n", val.c_str(),
                                ok ? "written to" : "NOT written to", configFile.c_str());
                    // the block carries the size that RUNS, never `Auto`'s 0
                    settings.v.screenX = dw;
                    settings.v.screenY = dh;
                    if (saveSettings) saveSettings = settings.v;
                    if (dw != dispW || dh != dispH) pendingDisplay = {dw, dh};
                    break;
                }
                if (v.screenX != dispW || v.screenY != dispH) {
                    pendingDisplay = {v.screenX, v.screenY};
                }
                break;
            case 3:
                if (clipFlag || unlimitedClip)
                    std::printf("options: clip distance %d m - held at the "
                                "command line's / the enhancement's\n", v.clipDistance);
                else {
                    clipInches = static_cast<double>(v.clipDistance) * omk::kInchesPerMetre;
                    clipReport = true;
                    std::printf("options: clip distance %d m = %.0f in "
                                "(sub_41D570 re-applies it to the scene)\n",
                                v.clipDistance, clipInches);
                }
                break;
            case 4:
                if (skyFlag < 0) drawSky = v.sky;
                std::printf("options: sky %s%s\n", v.sky ? "on" : "off",
                            skyFlag >= 0 ? " - held at --sky" : "");
                break;
            case 5:
                if (shadowFlag < 0) drawShadows = v.shadows;
                std::printf("options: shadows %s%s\n", v.shadows ? "on" : "off",
                            shadowFlag >= 0 ? " - held at --shadows" : "");
                break;
            case 6:
                if (!densityFlag) {
                    density = v.streetActivity;
                    session.setStreetActivity(density);
                }
                std::printf("options: street activity %d%s - `Slider_Init` reads it "
                            "when the next area loads, as the game's does\n",
                            v.streetActivity, densityFlag ? " - held at --density" : "");
                break;
            case 7:
                if (detailFlag < 0) shadowDetail = v.levelOfDetail;
                std::printf("options: level of detail %d%s\n", v.levelOfDetail,
                            detailFlag >= 0 ? " - held at --detail" : "");
                break;
            case 10: case 11: case 12:
                // read where they are played: the music every frame,
                // the other two by the next sound to start
                session.setMusicOption(v.volumeMusic);
                std::printf("options: volumes - attenuation dialogue %d, music %d, "
                            "effects %d dB\n", v.volumeDialogue, v.volumeMusic,
                            v.volumeEffects);
                break;
            case 8:
#if OMK_GPU_DUAL
                // THE SWITCH'S NRO WITH BOTH BACKENDS (`playgpu_switch.cpp`):
                // its two GPU entries are `[OMK] renderer`, written for the
                // next start - each takes the console's one window its own
                // way, so the running one stays
                if (optMenu.current(8) == 0 || optMenu.current(8) == 1) {
                    const std::string val = optMenu.current(8) == 1 ? "deko3d" : "gles";
                    settings.renderer = val;
                    const bool ok = omk::writeOptionsFile(configFile, {{"omk", "renderer", val}});
                    std::printf("options: Accélération 3D -> %s - %s %s; %s\n", val.c_str(),
                                ok ? "written to" : "NOT written to", configFile.c_str(),
                                (val == "deko3d") == gpuDeko ? "the one running"
                                                             : "taken at the next start");
                    break;
                }
#endif
                std::printf("options: Accélération 3D -> %d - NOT switched live: the "
                            "viewer picks its renderer at start (--software, "
                            "--vulkan)\n", optMenu.current(8));
                break;
            default:
                std::printf("options: row %d applied\n", item);
                break;
            }
        }
        // OMK's pages: their changes written to the config, the live ones applied
        omkOptionsServe();
        // `Oui` on "Sauvegarder les options": `sub_4092A0`, the
        // settings-only save - the 3496 bytes over the file's head,
        // or a new file of 256 empty slots behind them
        if (optMenu.takeSaveRequest()) {
            // the header carries the three binding tables verbatim, and boot
            // filled them from the compiled ones if there was no save
            const omk::SettingsBlock& out = settings.v;
            auto file = omk::readSaveFile(savesPath, dataRoot + "/IAM/GAMES");
            if (file.size() < omk::kSaveFileSize) file = omk::blankSaveFile(out);
            else omk::putSettings(file, out);
            if (omk::writeSaveFile(savesPath, file))
                std::printf("options: saved - the settings header written to %s\n",
                            savesPath.c_str());
            else
                std::fprintf(stderr, "options: could not write %s\n", savesPath.c_str());
        }
    }
}


// A DESTINATION the slider's call screen chose (`takeTravel`): the journey begins (from `modesScreenWalk`)
void PlayState::modesSliderTravel() {
    auto& session = *session_;
    if (const int row = walk->takeTravel(); row >= 0) {
        std::vector<const omk::Destination*> known;
        for (const auto& d : destinations)
            if (state.bit(omk::StateArray::AddressEnabled, d.bit))
                known.push_back(&d);
        if (row >= static_cast<int>(known.size())) {
            std::printf("slider: row %d is past the %zu enabled "
                        "destinations\n", row, known.size());
        } else if (!walk->travelIsJourney()) {
            // ---- THE SNEAK'S PAGE CALLS ONE ---------------------
            //
            // Screen 9's `param` is 0, so `sub_49BC60` takes the arm
            // that uses the PLAYER'S own position: a slider is armed
            // and comes to him, and the row he chose is remembered
            // (`dword_6A17CC = tag`) for the arrival camera. The
            // JOURNEY is a second confirm, on screen 7, once he is
            // aboard - which is why `MDSLIDIN` ends in
            // `UI_OpenScreen(7, ...)`.
            const auto* d = known[static_cast<std::size_t>(row)];
            float me[3] = {session.playerPos()[0], session.playerPos()[1],
                           session.playerPos()[2]};
            if (session.callSlider(me)) {
                sliderHold();                       // `sub_452570`: Screen_Fade(1), the hold
                // `dword_6A17CC = tag` - written only when the call
                // is accepted (`sub_49BC60`, `loc_49BCFA`)
                calledDestination = row;
                walk->closeScreen();            // `screen[+8] = 3`
                std::printf("slider: '%s' chosen - a slider is COMING "
                            "to %.0f %.0f %.0f. Wait for it, then walk "
                            "to it and press the action button\n",
                            d->name.c_str(), me[0], me[1], me[2]);
            } else {
                sliderRefused();
            }
        } else if (boarded && known[static_cast<std::size_t>(row)]->area
                               == session.residentSlot(session.activeSlot()).area) {
            // ...the RESIDENT area, not `state.currentArea()`: the
            // drive is possible exactly when the destination is in
            // the world the circuit belongs to, and the harness's
            // `--area` leaves the DB's current area at the save's
            // (237) while the world is Anekbah (0). Compared against
            // the DB, every journey in the fixture took the
            // other-area arm and was placed instead of driven.
            // ---- THE JOURNEY, inside this area --------------------
            //
            // Screen 7's row confirm: `sub_40E630(tag)` finds the
            // address, `sub_452570` with a slider already assigned
            // sets it to state 6, and `sub_456530` drives it to the
            // lane nearest that address. He is on it the whole way.
            const auto* d = known[static_cast<std::size_t>(row)];
            const auto& rs = session.residentSlot(session.activeSlot());
            const omk::Address* ad = nullptr;
            for (const auto& x : rs.addresses) if (x.id == d->bit) ad = &x;
            if (ad && session.sliders().sendCalledTo(ad->pos)) {
                sliderHold();                       // `sub_452570`: Screen_Fade(1), the hold
                journeyTo = d->bit;
                std::printf("slider: JOURNEY to '%s' - state 6, driving "
                            "to the lane nearest address %d\n",
                            d->name.c_str(), d->bit);
            } else {
                std::printf("slider: '%s' has no road within reach - "
                            "the journey FAILS (text 42)\n", d->name.c_str());
            }
        } else {
            // ---- THE JOURNEY, to another AREA -------------------
            //
            // `sub_40E630` loads the area first and only then looks
            // for a lane; the circuit changes under the vehicle. Not
            // driven here: the port loads the area and places him,
            // which is the arrive arm, and says so.
            const auto* d = known[static_cast<std::size_t>(row)];
            const int wasArea = state.currentArea();
            // ...FROM ABOARD, and it is not a bare placement: after
            // `sub_40E630`'s load, `sub_452570` runs against the NEW
            // pool - the lane nearest the destination, `sub_452CC0`
            // relinking a vehicle THERE (not at the top of the lane),
            // state 6 - so `sub_456530` case 6 finds it within its 117
            // at once and it ARRIVES: the stop, the exit clip, camera
            // 17, the release. This dropped him at the address bare.
            const bool wasAboard = boarded;
            if (d->area != wasArea) {
                state.setCurrentArea(static_cast<std::int16_t>(d->area));
                session.loadArea(d->area);
            }
            bool arrived = false;
            if (wasAboard) {
                const auto& rs2 = session.residentSlot(session.activeSlot());
                const omk::Address* ad2 = nullptr;
                for (const auto& x : rs2.addresses) if (x.id == d->bit) ad2 = &x;
                if (ad2 && session.sliders().arriveAt(ad2->pos)) {
                    sliderHold();                       // `sub_452570`: Screen_Fade(1), the hold
                    journeyTo = d->bit;
                    arrived = true;
                    std::printf("slider: JOURNEY to '%s' in area %d - loaded, "
                                "the slider relinked at the lane nearest address "
                                "%d with him aboard, state 6; %d vehicles live in "
                                "the new pool\n",
                                d->name.c_str(), d->area, d->bit,
                                session.sliders().liveVehicles());
                } else {
                    session.sliders().dismountCalled();
                    boarded = false;
                    std::printf("slider: '%s' - area %d has no road within reach "
                                "of address %d; placing him instead\n",
                                d->name.c_str(), d->area, d->bit);
                }
            }
            // The address whose `+14` is this record's own bit - the
            // one number that joins the two tables.
            const bool changed = d->area != wasArea;
            const bool placed = arrived ? true : session.placeActorAt(d->bit);
            session.requestCamera(0, 0);
            // `Screen_Fade(0)` is `fade.from_black` - it CLEARS the
            // load's black at the exit (case 8 calls it every tick of
            // H_SLDOUT), not a sixty-frame dip: the dip belongs only
            // to the bare placement, and on the aboard path it is a
            // fade that should not be there.
            if (!arrived) session.startColourFade(4, 0u, 60.0f);
            // ONLY WHEN THE AREA ACTUALLY CHANGED. Dropping
            // `playerReady` asks the hand-over gate to build the
            // player again for a new area's set, which is right after
            // a load and WRONG without one: nothing rebuilds him, so
            // there is no player left at all and control goes with
            // him. A reader met exactly that - *"calling a slider
            // with the sneak teleports me and makes the character
            // disappear"* - and every headless test of this path had
            // taken the other branch, because the fixture save's area
            // is 237 and every destination is in 0, 1, 64 or 101.
            // Travelling INSIDE the city you are standing in is the
            // common case and was the untested one.
            // ONLY WHEN THERE IS NO CONTROLLER YET. The hand-over gate
            // that rebuilds him and sets `playerReady` runs on
            // `!player`; with a controller already alive an area
            // change keeps him ("he keeps walking", the walk-through
            // path above). Dropping `playerReady` here with `player`
            // alive left it false for ever, and the model eviction
            // keeps his model only while `playerReady` - so in a city
            // where no staged actor wears HO1_FN (Qalisar) Kay'l was
            // thrown away on the first frame. The reader, twice:
            // *"the character disappearing"*.
            if (changed && !player) {
                playerReady = false; adventure = false;
                forceAdventure = true;
            }
            if (player && !arrived) {
                const float at[3] = {session.playerPos()[0],
                                     session.playerPos()[1],
                                     session.playerPos()[2]};
                player->placeAt(at, session.playerYaw());
            }
            if (!arrived)
            std::printf("slider: '%s' - area %d -> %d, address %d %s"
                        " at %.0f %.0f %.0f facing %.0f\n",
                        d->name.c_str(), wasArea, d->area, d->bit,
                        placed ? "placed him" : "IS NOT IN THAT AREA",
                        session.playerPos()[0], session.playerPos()[1],
                        session.playerPos()[2], session.playerYaw());
        }
    }
}


// A SAVE the walk asked for (`takePendingSave`), written to its slot (from `modesScreenWalk`)
void PlayState::modesSaveRequest() {
    auto& session = *session_;
    if (const int slot = walk->takePendingSave(); slot >= 0) {
        // ONE RING, through `Actor_GetProperty` / `Actor_SetProperty`
        // (events 44 and 45, property 5) exactly as the callback
        // does - and only when it has one to spend, which is the
        // `jz` that skips the decrement without skipping the write.
        const int had = state.rings();
        if (had > 0) state.setRings(had - 1);
        state.setCurrentArea(static_cast<std::int16_t>(session.activeArea()));
        state.setCurrentScene(static_cast<std::int16_t>(
            session.residentSlot(session.activeSlot()).scene));
        state.setPlacement(session.playerPos(), session.playerYaw());
        omk::SaveSlot out;
        out.name = loadedName.empty() ? std::string("OMK") : loadedName;
        out.day  = state.clockDay();
        out.time = state.clock();
        out.state = state;
        // the picture taken on the screen's first frame (`saveThumb`); `fb`
        // only if none was (a frame that never composed the world)
        const auto thumb = !saveThumb.empty() ? saveThumb : omk::thumbFromRgb565(fb.px, fb.w, fb.h);
        auto file = omk::readSaveFile(savesPath, dataRoot + "/IAM/GAMES");
        if (file.size() < omk::kSaveFileSize)
            file = omk::blankSaveFile(saveSettings ? *saveSettings
                                                   : omk::defaultSettingsBlock());
        if (saveSettings) omk::putSettings(file, *saveSettings);
        if (omk::writeSaveSlot(file, slot, out, thumb) &&
            omk::writeSaveFile(savesPath, file))
            std::printf("save: slot %d written - '%s', %s %s, area %d "
                        "scene %d; %d anneau%s left\n", slot,
                        out.name.c_str(), omk::formatDate(out.day).c_str(),
                        omk::formatTime(out.time).c_str(),
                        state.currentArea(), state.currentScene(),
                        state.rings(), state.rings() == 1 ? "" : "x");
        else
            std::fprintf(stderr, "save: slot %d could not be written\n", slot);
    }
}


// THE OPEN SCREEN CLOSING on its own terms - the pause screen's not the others' (from `modesScreenWalk`)
void PlayState::modesScreenClosing(bool screenLeaving, omk::Inventory& inv) {
    auto& session = *session_;
    if (walk->closing()) {
        // held by oscillator 5: nothing leaves this frame
    } else if (screenLeaving && openScreen == omk::screen::Pause) {
        std::printf("screen %d PAUSE GAME closed - the world runs "
                    "again\n", openScreen);
        walk.reset();
        openScreen = -1;
        screenFromScript = true;
    } else if (screenLeaving && openScreen == omk::screen::HighScore) {
        // its close slot is the generic `Ui_CloseScreenDefault`: no
        // event 26, no list - and `sub_466B60` again only if the
        // player is still held, which a level page already undid
        std::printf("screen 36 HIGH-SCORE closed - the generic close\n");
        if (!highScore.released) releaseFromScreen(openScreen, "the high score's generic close");
        walk.reset();
        openScreen = -1;
        screenFromScript = true;
        highScore.released = false;
    } else if (screenLeaving && !screenFromScript) {
        std::printf("screen %d closed by the player - event %d, object "
                    "list %d\n", openScreen, omk::kEventSneakClose,
                    inv.openedList());
        inv.closeList();          // Game_RaiseEvent(26, 0)
        releaseFromScreen(openScreen, "closed by the player");
        walk.reset();
        openScreen = -1;
        screenFromScript = true;
    } else if (walk->answer() >= 0) {
        const int uiVar = session.pendingUiVar();
        session.answerUi(walk->answer());
        // printed from what the SESSION stored, not from the answer
        // handed over: the two differ whenever the write misses
        std::printf("screen %d answered %d -> the script resumes"
                    " (variable %d now %d)\n", openScreen, walk->answer(),
                    uiVar, uiVar >= 0 ? int(state.var(uiVar)) : -1);
        // ...and as a record (`verify.py: engine: close button`): the
        // variable as STORED, and how the walk closed - `closeNow` logs its
        // reason last ("close (TAB)", "close (0x0042A990)")
        omk::event("ui.answer", {{"screen", openScreen}, {"value", walk->answer()},
                                 {"var", uiVar}, {"stored", uiVar >= 0 ? int(state.var(uiVar)) : -1},
                                 {"how", walk->log().empty() ? std::string() : walk->log().back()}});
        releaseFromScreen(openScreen, "answered");
        walk.reset();
        openScreen = -1;
    } else if (walk->closed()) {
        // The player LEFT the screen without choosing. `UI_OpenScreen`
        // parks the caller and presets the answer `dword_930750` to
        // -1; every close path - `UI_SendAnswer` and the two ESC/TAB
        // closes in 21_d3d.c (0x4034xx, 0x4035xx) - posts event 5
        // with whatever it holds, and `Game_HandleEvent` case 5 does
        // `Var_Set(var, answer)` and writes status 1 regardless. So
        // leaving IS an answer, -1, and the script resumes with it -
        // AREA 118's takes that branch as the unseeded opening. No
        // `break` out of the loop: the engine has no quit here.
        std::printf("screen %d closed without an answer -> -1, "
                    "the script resumes\n", openScreen);
        // A SHOP's close callback is `Ui_CloseShop` (0x004AE7E0):
        // `Game_RaiseEvent(26, 0)` and then the generic close. Case 26
        // clears the open list only when it is list 0 - the bank's.
        // MULTIPLAN's close `0x004B02D0` is the same two calls - and
        // nothing on screen 2 writes `dword_930750`, so its thirteen
        // answer-keeping sites always read back this -1.
        if ((openScreen >= 20 && openScreen <= 28) || openScreen == omk::screen::LibLahorey ||
            openScreen == omk::screen::Multiplan) {
            const int was = inv.openedList();
            inv.closeList();          // Game_RaiseEvent(26, 0)
            std::printf("screen %d close: event 26, open list %d -> %d\n",
                        openScreen, was, inv.openedList());
        }
        session.answerUi(-1);
        releaseFromScreen(openScreen, "closed without an answer");
        walk.reset();
        openScreen = -1;
    }
}


int PlayState::modesQuitLoad() {
    OMK_ZONE("modes: quit load");   // the profiler (todo/debug-tools.md 6)
    auto& session = *session_;
    bool done = false;
    do {
        // ---- THE QUIT `Quitter le jeu` ASKED FOR, served between pumps
        //
        // `Script_Pump(1)` (0x00407DC0) opens with
        //
        //     if (dword_4E6C9C) { Script_Pump(3);      // tear the game down
        //                         dword_4E6C9C = 0;
        //                         Script_Pump(2);      // Game_NewGame
        //                         Screen_FadeFromColor(0xFFFFFF, 15, 0); }
        //
        // and `Script_Pump(2)` is `Game_NewGame` (0x0040E060) - reset the
        // session, load `IAM\START` over a zeroed DB, apply it. So the
        // engine does NOT exit here: `Quitter le jeu` ends the GAME and
        // starts a fresh one, which walks straight back out through AREA
        // 118's startup script into `ui.open 29`, the start menu. Quitting
        // the PROGRAM is the start menu's own `Quitter`, a different item on
        // a different screen.
        //
        // **And so does the port** (`todo/drift-audit.md` S3 and T1).
        // `game.restart` (op 152) needs the same restart and
        // `Session::restart` serves it - both pools freed,
        // `IAM\START`, AREA 118 - while the frontend drops the old world
        // (`Session::restarts()`). This is the SAME flag op 152 writes, so the
        // pause screen's `Oui` and the sneak's quit tab are `requestRestart()`
        // and the next pump does the rest.
        //
        // It is also the ONLY way the original loads in the middle of a
        // session: screen 30 hides `Charger` (`Ui_BuildLoadPanel`) and the
        // pause menu has no load, so a load mid-game is quit -> the start
        // menu -> `Charger`, after the restart has already dropped the player.
        // The pending load below therefore never meets a live controller -
        // the state `todo/drift-audit.md` T1 was written about.
        if (quitRequested) {
            quitRequested = false;
            session.requestRestart();
            std::printf("frame %ld: `Quitter le jeu` confirmed - dword_4E6C9C = 1, the "
                        "restart served at the next pump\n", frameNo);
        }

        // ---- THE PENDING LOAD, served the way `sub_408410` serves it
        //
        //     if (!dword_4E6C7C && dword_4C09B4 != -1) {
        //         v1 = playerActorRec[+396];
        //         Game_LoadSave(dword_4C09B4);
        //         dword_4C09B4 = -1;
        //         playerActorRec[+396] = v1;
        //         Screen_FadeFromColor(0xFFFFFF, 15, 0);
        //     }
        //     Script_Pump(...)
        //
        // - so it happens BETWEEN pumps, one-shot, and the screen is already
        // gone by then.  `Game_LoadSave` is the slot's name, day, time and DB
        // into `State_Apply`, which relocates, copies the header's scene into
        // the scene-per-area table and calls `Area_Load` (GAME_STATE 5a).
        // `if (!dword_4E6C7C && dword_4C09B4 != -1)` - and `dword_4E6C7C` is
        // the BOOT STARTUP CONTEXT (`bootCtx_`, AREA 118's own `+4` script).
        // So a load WAITS while that script is still running, which is what
        // gives the Grid sequence time to play: `Charger` answers 0, the
        // script's `var19 == 0` arm flies the cameras and ends, the context
        // frees, and only then does the save land. Serve it any earlier and
        // the fly-through is replaced by the apartment a frame later.
        if (pendingLoadSlot >= 0 && session.bootContext() < 0) {
            const int slotNo = pendingLoadSlot;
            pendingLoadSlot = -1;
            // the slot's 8232 bytes alone, not the ~8.4 MB file held through
            // the area load below
            if (const auto sl = omk::readSaveSlotAt(omk::saveFileInUse(savesPath, dataRoot + "/IAM/GAMES"),
                                                    slotNo)) {
                state = sl->state;
                state.setClockDay(sl->day);
                state.setClock(sl->time);
                // `State_Apply`'s first act, before `Area_Load` reads it back
                state.setSceneOfArea(state.currentArea(), state.currentScene());
                state.placementWorld(savedAt, savedYaw);
                haveSavedPlacement = state.playerActorId() != -1;
                loadedName = sl->name;
                sliderForget("load");
                session.loadArea(state.currentArea());
                if (haveSavedPlacement)
                    session.setPlayerPosition(savedAt, savedYaw);
                session.requestCamera(0, 0);
                // the hand-over gate rebuilds the player for the new area,
                // on the same terms `--slot` gets: a resume does not wait for
                // the scene's beats to finish before handing over
                playerReady = false; adventure = false;
                forceAdventure = true;
                // `Screen_FadeFromColor(0xFFFFFF, 15, 0)` is
                // `Screen_StartColorFade(2, 0xFFFFFF, 15, 0)` - mode 2, the
                // "from" arm, fifteen frames, and in WHITE rather than the
                // black every other fade in the game uses.
                session.startColourFade(2, 0xFFFFFFu, 15.0f);
                std::printf("load: slot %d '%s', %s %s, area %d scene %d, "
                            "standing at %.0f %.0f %.0f facing %.0f\n",
                            slotNo, sl->name.c_str(),
                            omk::formatDate(sl->day).c_str(),
                            omk::formatTime(sl->time).c_str(),
                            state.currentArea(), state.currentScene(),
                            savedAt[0], savedAt[1], savedAt[2], savedYaw);
            } else {
                std::fprintf(stderr, "load: slot %d cannot be read\n", slotNo);
            }
        }

        // A NEW GAME UNDER US - `game.restart` (op 152) served by the pump:
        // the Session has freed both slots and booted `IAM\START` again, so
        // nothing this frontend holds for the old world stands. The player
        // controller, every staged and parked body, a fight, a ride and a
        // parked move go; the hand-over rebuilds the player when the new
        // world gives one, as at boot (todo/drift-audit.md S3).
        if (session.restarts() != restartsSeen) {
            restartsSeen = session.restarts();
            if (fightRun.active) {
                fightRun.active = false;
                dropLibrary(fightRt);
                fightRun.fight.reset();
                fightRun.foeChannel.reset();
            }
            fightRun.body = nullptr;
            sliderForget("restart");
            player.reset();
            playerReady = false; adventure = false; forceAdventure = false;
            // every body leaves the spatial index with its staging, as
            // `Actor_Detach` would take it out
            for (const auto& up : staged) session.dropActorBody(up->key);
            for (const auto& up : parked) session.dropActorBody(up->key);
            staged.clear();
            parked.clear();
            moveWaitCtx = -1; moveWaitGroup = -1;
            in_->installScheme(0);
            ++texPool.composition;
            std::printf("frame %ld: restart - the frontend dropped the player, the "
                        "bodies and any mode; area %d boots\n", frameNo, session.currentArea());
            // the colour fade as the restart left it: `game.restart`'s
            // `Screen_FadeFromColor(0xFFFFFF, 15, 0)` is mode 2 from white at
            // full weight; the attract mode's direct phases start none
            omk::event("restart", {{"frame", frameNo}, {"area", session.currentArea()},
                                   {"fade_mode", session.colourFade().mode},
                                   {"fade_colour", static_cast<long>(session.colourFade().colour)},
                                   {"fade_weight", static_cast<double>(session.colourFade().weight())}});
        }

        if (session.areasEntered() != lastArea) {
            lastArea = session.areasEntered();
            if (lastArea > 0) std::printf("area transition %d\n", lastArea);
        }

        // WHICH `.SCX` IS RESIDENT, every time it changes. A transition is
        // supposed to swap it (`Session::reloadScene`), and if it does not
        // the destination's `scx.play*` have no objects to start - every one
        // of its bodies then falls back to the bank idle, or for a character
        // with no bank to the REST pose, standing on his 20-byte placement
        // record instead of his program's path.
        {
            static std::string scxWas = "-";
            const std::string now = session.scene().loaded() ? session.scene().file() : "(none)";
            if (now != scxWas) {
                scxWas = now;
                std::printf("[scx] frame %ld  resident scene is now %s (%zu objects)\n", frameNo,
                            now.c_str(),
                            session.scene().loaded()
                                ? session.scene().scene().scene().objects.size() : 0u);
            }
        }
        done = true;
    } while (false);
    return done ? phase::Continue : phase::EndLoop;
}

// `sub_452570` refused the call (0x0049D400's `loc_49D44C`, `sub_49BC60`'s
// `loc_49BD23`): `Ui_ScreenString(screen, 42)` - "Aucun Slider disponible !"
// - started on oscillator 0 (`sub_42B820(0, -1, text)`, 5000 ms), and the page
// stays up. The port closed the page and said nothing (drift audit B5).
void PlayState::sliderRefused() {
    const auto& fs = *fs_;
    static const auto sneakText = omk::iamStrings(fs, "IAM/Sneak");
    sneakEcho = sneakText.size() > 42 ? sneakText[42] : std::string();
    sneakEchoMs = static_cast<long>(front.ticksMs());
    std::printf("slider: the call is REFUSED (sub_452570 -> 0) - the page stays "
                "up and flashes string 42 '%s'\n", sneakEcho.c_str());
}

// `sub_452570`'s accepting tail, for a call and for a journey alike:
// `Screen_Fade(1); Actor_HoldAnimation(player, 1)` - the black fade's bands
// and the player HELD (his input cut, his channel ticking with nothing
// pressed) until the slider has come (`sub_456530` case 2) or he starts
// getting out (`sub_45C680` case 8). The port did neither, so he walked
// about blind while the camera watched the slider (drift audit A4).
void PlayState::sliderHold() {
    auto& session = *session_;
    session.startBlackFade(true);
    session.holdPlayer(true);
    std::printf("frame %ld: sub_452570 - Screen_Fade(1) and the player HELD\n", frameNo);
}

// A LOAD OR A RESTART UNDER A RIDE (drift audit B9). The Session's pool goes
// with the old world (`Slider_Init` builds a fresh one, `dword_8F5E44` is
// gone with it), and the player record comes back from the save at ACTOR_STATE
// 1 - so nothing of a ride can stand in the frontend either. This kept
// `boarded`, `boarding` and `leaving`, and a `boarded` left set blocks the
// walker for good: loaded while seated, he could never move again. The
// remembered destination (`dword_6A17CC`) is NOT touched - neither path
// writes it.
void PlayState::sliderForget(const char* why) {
    auto& session = *session_;
    const bool any = ride || boarding || boarded || leaving || sliderCam.mode >= 0;
    ride.reset();
    boarding = false; boarded = false; leaving = false;
    journeyTo = -1;
    sliderCam.mode = -1;
    sliderPrevState = 0;
    boardAt = -1;
    session.holdPlayer(false);
    if (any)
        std::printf("frame %ld: %s - the ride, the boarding and the slider camera "
                    "dropped with the old world (now ride %d boarding %d boarded %d "
                    "leaving %d camera %d held %d)\n", frameNo, why, ride ? 1 : 0, boarding ? 1 : 0,
                    boarded ? 1 : 0, leaving ? 1 : 0, sliderCam.mode,
                    session.playerAnimHeld() ? 1 : 0);
}

// `UI_CloseAllScreens` (0x0042A340): every slot whose state is not 0 has its
// definition's close callback (`+20`) called ONCE - it does not set `+8 = 3`,
// so a close that refuses leaves the screen up. Five callers: op 137,
// `Actor_LeaveDialogueMode` out of ACTOR_STATE 17, the area unload
// (`sub_4193E0`, behind `UI_CountOpenScreens`), `sub_456C70`'s event-43 arm
// with the player in state 9, and `04_sys.c`'s cases 9/0x11. The port has
// one screen up at most, in `walk`.
//
// The one close that refuses is `Ui_CloseSneakFamily`'s VIDEOPHONE arm
// (0x0049B610, `screen+4 == 2`, no SHOOT HUMAN up - and SHOOT HUMAN cannot be
// up beside it here, since the port holds one screen):
//
//     if (!dword_670BF0) {
//         if (Ui_OscillatorFlags(Ui_Oscillator(5), 1) && !g_RestartRequest)
//             return;                              // the delay still running
//         byte_90E155 = 1; Game_RaiseEvent(26, 0); return Ui_CloseScreenDefault(s);
//     }
//     dword_670BF0 = 0;
//     if (player && dword_90E0DC) sub_466B60(player);
//     return Ui_StartOscillator(5, 100, s);
//
// `sub_466B60` puts the player back in ACTOR_STATE 1 (8 if `[102]` was 8),
// sets `byte_90E155 = 1` - the world's full-screen view back on under the
// device for its last 100 ms - and raises event 5 only if a script is still
// parked (`dword_930744 != -1`), which it is not: the open's own
// `UI_SendAnswer` already sent the answer and wrote -1 there. The player
// state half has nothing to undo in the port (no state 9 under a screen).
void PlayState::closeAllScreens(const char* who) {
    auto& inv = *inv_;
    if (!walk || walk->closed() || openScreen < 0) {
        std::printf("frame %ld: UI_CloseAllScreens (%s) - no screen up\n", frameNo, who);
        return;
    }
    if (openScreen != omk::screen::Videophone) {
        std::printf("frame %ld: UI_CloseAllScreens - screen %d closes (%s)\n", frameNo,
                    openScreen, who);
        walk->closeScreen();
        return;
    }
    if (videophoneCall) {
        videophoneCall = false;
        callWorldBack = true;
        callCloseLeftMs = 100.0;
        releaseFromScreen(openScreen, "UI_CloseAllScreens, the videophone's sub_466B60");
        std::printf("frame %ld: UI_CloseAllScreens (%s) - screen 0 VIDEOPHONE REFUSES: "
                    "dword_670BF0 cleared, sub_466B60 (the world view back on), oscillator "
                    "5 started for 100 ms\n", frameNo, who);
        return;
    }
    if (callCloseLeftMs > 0.0) {
        std::printf("frame %ld: UI_CloseAllScreens (%s) - screen 0 VIDEOPHONE refuses "
                    "again: oscillator 5 still running (%.1f ms left)\n", frameNo, who,
                    callCloseLeftMs);
        return;
    }
    std::printf("frame %ld: UI_CloseAllScreens (%s) - screen 0 VIDEOPHONE closes (event "
                "%d, object list %d)\n", frameNo, who, omk::kEventSneakClose, inv.openedList());
    inv.closeList();                  // Game_RaiseEvent(26, 0)
    walk.reset();
    openScreen = -1;
    screenFromScript = true;
    callWorldBack = false;
}

// THE RELEASE OF ACTOR_STATE 9 - `sub_466B60` / `Actor_TickUiHeld` case 3 -
// and its held-object press (`Session::releaseFromScreen` has the reading).
// Only a screen that HELD him releases him: `UI_LoadScreen` writes state 9
// for every screen without the `0x40000` bit, and the three that carry it
// (PAUSE GAME, the two SHOOT screens) leave him in his state. Called where a
// screen closes, before `openScreen` forgets which one it was.
void PlayState::releaseFromScreen(int screen, const char* who) {
    auto& session = *session_;
    if (screen < 0 || uiWidgets.worldBehind(screen)) return;
    if (session.heldSlotOf(-1) == -1) return;      // `a1[41]`: empty hands
    const bool pressed = session.releaseFromScreen();
    std::printf("frame %ld: screen %d released the player (%s) holding object %d - "
                "event 6 %s\n", frameNo, screen, who,
                session.objectSlotId(session.heldSlotOf(-1)),
                pressed ? "pressed: the armed zone's activate runs with it in hand"
                        : "refused: no zone armed, it stays in his hand");
    omk::event("ui.release.held", {{"screen", screen},
                                   {"object", session.objectSlotId(session.heldSlotOf(-1))},
                                   {"pressed", pressed ? 1 : 0}});
}
