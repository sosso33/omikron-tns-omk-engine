// SPDX-License-Identifier: GPL-3.0-or-later
#include "formats/bytes.h"
#include "script/savefile.h"

#include "platform/datafs.h"
#include "platform/hostfs.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <string>

namespace omk {
namespace {

using omk::le::i32;

}  // namespace

std::optional<SettingsBlock> readSettingsBlock(std::span<const std::byte> d) {
    if (d.size() < kSaveHeader) return std::nullopt;
    const auto* b = reinterpret_cast<const unsigned char*>(d.data());
    // the magic `SaveDir_Load` gates on, before anything is believed
    static const char kMagic[] = "OMK_SAVE";
    for (int i = 0; i < 8; ++i)
        if (b[i] != static_cast<unsigned char>(kMagic[i])) return std::nullopt;

    auto u32 = [&](std::size_t o) {
        return static_cast<std::uint32_t>(b[o]) | (static_cast<std::uint32_t>(b[o + 1]) << 8) |
               (static_cast<std::uint32_t>(b[o + 2]) << 16) | (static_cast<std::uint32_t>(b[o + 3]) << 24);
    };
    auto i16 = [&](std::size_t o) {
        return static_cast<int>(static_cast<std::int16_t>(
            static_cast<std::uint16_t>(b[o]) | (static_cast<std::uint16_t>(b[o + 1]) << 8)));
    };

    SettingsBlock s;
    s.version           = u32(8);
    s.screenX           = i16(12);
    s.screenY           = i16(14);
    s.sky               = b[16] != 0;
    s.shadows           = b[17] != 0;
    s.clipDistance      = static_cast<int>(u32(20));
    s.volumeDialogue    = static_cast<int>(u32(24));
    s.volumeMusic       = static_cast<int>(u32(28));
    s.volumeEffects     = static_cast<int>(u32(32));
    s.sound3d           = b[36] != 0;
    s.subtitles         = b[37] != 0;
    s.fightDifficulty   = i16(38);
    s.shootDifficulty   = i16(40);
    s.combatCamera      = b[42];
    s.mouseSensitivityX = i16(44);
    s.mouseSensitivityY = i16(46);
    s.mouseInverted     = b[48] != 0;
    s.forceFeedback     = b[49] != 0;
    for (std::size_t k = 0; k < 56; ++k) {
        s.keyboard[k] = u32(kBindKeyboard + k * 4);
        s.mouse[k]    = u32(kBindMouse    + k * 4);
        s.joystick[k] = u32(kBindJoystick + k * 4);
    }
    // `dword_90E724`: the low half is the display driver's and `SaveDir_Load`
    // clears it for a 0x10000 file, so only these two bytes persist.
    s.streetActivity = b[1446];
    s.levelOfDetail  = b[1447];
    // the shooting range's four pages of five - `sub_4ADAD0`'s own base and
    // stride, read here so the screen has something to draw and a save has
    // somewhere to keep it
    for (std::size_t k = 0; k < s.highScores.size(); ++k) {
        const std::size_t o = kHighScoreTable + k * kHighScoreStride;
        std::string nm;
        for (std::size_t c = 0; c < 32 && b[o + c] != 0; ++c)
            nm.push_back(static_cast<char>(b[o + c]));
        s.highScores[k].name = nm;
        s.highScores[k].ms   = static_cast<std::int32_t>(u32(o + 32));
    }
    return s;
}

SettingsBlock defaultSettingsBlock() { return SettingsBlock{}; }

namespace {
// A slot's name, date and DB out of `d` at `base` - the whole file's bytes
// (`readSaveSlot`) or the slot's alone, read on their own (`readSaveSlotAt`).
std::optional<SaveSlot> slotFrom(std::span<const std::byte> d, std::size_t base) {
    if (base + kSaveSlotDb + kGameDbSize > d.size()) return std::nullopt;
    SaveSlot s;
    for (std::size_t k = 0; k < 32; ++k) {
        const auto c = static_cast<unsigned char>(d[base + k]);
        if (!c) break;
        s.name.push_back(static_cast<char>(c));
    }
    s.day  = i32(d, base + 32);
    s.time = i32(d, base + 36);
    s.state = GameState::fromBytes(d.subspan(base + kSaveSlotDb, kGameDbSize));
    return s;
}
}  // namespace

std::optional<SaveSlot> readSaveSlot(std::span<const std::byte> d, int slot) {
    if (slot < 0) return std::nullopt;
    return slotFrom(d, kSaveHeader + kSaveSlotSize * static_cast<std::size_t>(slot));
}

std::optional<SaveSlot> readSaveSlotAt(const std::string& path, int slot) {
    if (slot < 0) return std::nullopt;
    const auto d = readSaveBytes(path, kSaveHeader + kSaveSlotSize * static_cast<std::size_t>(slot),
                                 kSaveSlotDb + kGameDbSize);
    return slotFrom(d, 0);
}

// ------------------------------------------------------------------ writing
namespace {

void p32(std::vector<std::byte>& d, std::size_t o, std::uint32_t v) {
    if (o + 4 > d.size()) return;
    for (int k = 0; k < 4; ++k)
        d[o + static_cast<std::size_t>(k)] = static_cast<std::byte>((v >> (8 * k)) & 0xFF);
}
void p16(std::vector<std::byte>& d, std::size_t o, std::uint16_t v) {
    if (o + 2 > d.size()) return;
    d[o]     = static_cast<std::byte>(v & 0xFF);
    d[o + 1] = static_cast<std::byte>(v >> 8);
}
std::size_t slotBase(int slot) {
    return kSaveHeader + kSaveSlotSize * static_cast<std::size_t>(slot);
}
bool slotOk(const std::vector<std::byte>& f, int slot) {
    return slot >= 0 && slot < static_cast<int>(kSaveSlots) &&
           slotBase(slot) + kSaveSlotSize <= f.size();
}

}  // namespace

std::vector<std::byte> settingsBytes(const SettingsBlock& s) {
    std::vector<std::byte> d(kSaveHeader, std::byte{0});
    static const char kMagic[] = "OMK_SAVE";
    for (int i = 0; i < 8; ++i) d[static_cast<std::size_t>(i)] = static_cast<std::byte>(kMagic[i]);
    p32(d, 8, s.version);
    p16(d, 12, static_cast<std::uint16_t>(s.screenX));
    p16(d, 14, static_cast<std::uint16_t>(s.screenY));
    d[16] = static_cast<std::byte>(s.sky ? 1 : 0);
    d[17] = static_cast<std::byte>(s.shadows ? 1 : 0);
    p32(d, 20, static_cast<std::uint32_t>(s.clipDistance));
    p32(d, 24, static_cast<std::uint32_t>(s.volumeDialogue));
    p32(d, 28, static_cast<std::uint32_t>(s.volumeMusic));
    p32(d, 32, static_cast<std::uint32_t>(s.volumeEffects));
    d[36] = static_cast<std::byte>(s.sound3d ? 1 : 0);
    d[37] = static_cast<std::byte>(s.subtitles ? 1 : 0);
    p16(d, 38, static_cast<std::uint16_t>(s.fightDifficulty));
    p16(d, 40, static_cast<std::uint16_t>(s.shootDifficulty));
    d[42] = static_cast<std::byte>(s.combatCamera);
    p16(d, 44, static_cast<std::uint16_t>(s.mouseSensitivityX));
    p16(d, 46, static_cast<std::uint16_t>(s.mouseSensitivityY));
    d[48] = static_cast<std::byte>(s.mouseInverted ? 1 : 0);
    d[49] = static_cast<std::byte>(s.forceFeedback ? 1 : 0);
    for (std::size_t k = 0; k < 56; ++k) {
        p32(d, kBindKeyboard + k * 4, s.keyboard[k]);
        p32(d, kBindMouse    + k * 4, s.mouse[k]);
        p32(d, kBindJoystick + k * 4, s.joystick[k]);
    }
    d[1446] = static_cast<std::byte>(s.streetActivity);
    d[1447] = static_cast<std::byte>(s.levelOfDetail);
    for (std::size_t k = 0; k < s.highScores.size(); ++k) {
        const std::size_t o = kHighScoreTable + k * kHighScoreStride;
        const std::string& nm = s.highScores[k].name;
        for (std::size_t c = 0; c < 32; ++c)
            d[o + c] = static_cast<std::byte>(c < nm.size() ? nm[c] : '\0');
        p32(d, o + 32, static_cast<std::uint32_t>(s.highScores[k].ms));
    }
    return d;
}

std::vector<std::byte> blankSaveFile(const SettingsBlock& s) {
    std::vector<std::byte> f(kSaveFileSize, std::byte{0});
    const auto head = settingsBytes(s);
    std::copy(head.begin(), head.end(), f.begin());
    return f;
}

int insertHighScore(std::array<SettingsBlock::HighScore, 20>& t,
                    const std::string& name, std::int32_t score, int table) {
    if (table < 0 || table > 3) return -1;
    auto* rows = t.data() + table * 5;
    int at = -1;
    int k = 0;
    // `while (a2 >= result[8] && u8(result, 0)) { ++v4; result += 9; if (v4 >= 5) goto LABEL_7; }`
    while (score >= rows[k].ms && !rows[k].name.empty()) {
        if (++k >= 5) break;
    }
    if (k < 5) at = k;
    if (at == -1) return -1;
    for (int r = 4; r > at; --r) rows[r] = rows[r - 1];   // the `qmemcpy(v7, v7 - 36, 0x24)` loop
    rows[at].name = name.substr(0, std::min<std::size_t>(name.size(), 32));
    rows[at].ms = score;
    return at;
}

bool putSettings(std::vector<std::byte>& file, const SettingsBlock& s) {
    if (file.size() < kSaveHeader) return false;
    const auto head = settingsBytes(s);
    std::copy(head.begin(), head.end(), file.begin());
    return true;
}

bool writeSaveSlot(std::vector<std::byte>& file, int slot, const SaveSlot& s,
                   std::span<const std::byte> thumb) {
    if (!slotOk(file, slot)) return false;
    const std::size_t b = slotBase(slot);
    for (std::size_t k = 0; k < 32; ++k)
        file[b + k] = k < s.name.size() ? static_cast<std::byte>(s.name[k]) : std::byte{0};
    p32(file, b + 32, static_cast<std::uint32_t>(s.day));
    p32(file, b + 36, static_cast<std::uint32_t>(s.time));
    // `State_Save` un-relocates the six array pointers before the copy.  Over
    // a base of 0 they are already file-relative here, so what `unrelocate`
    // does is the rest of that function's first half; the bytes are then
    // copied out as they stand.
    GameState st = s.state;
    st.unrelocate();
    const auto db = st.raw();
    for (std::size_t k = 0; k < kGameDbSize; ++k)
        file[b + kSaveSlotDb + k] = k < db.size() ? db[k] : std::byte{0};
    for (std::size_t k = 0; k < kSaveShot; ++k)
        file[b + kSaveSlotDb + kGameDbSize + k] =
            k < thumb.size() ? thumb[k] : std::byte{0};
    return true;
}

bool clearSaveSlot(std::vector<std::byte>& file, int slot) {
    if (!slotOk(file, slot)) return false;
    file[slotBase(slot)] = std::byte{0};
    return true;
}

int deleteProfile(std::vector<std::byte>& file, const std::string& name) {
    int n = 0;
    for (int i = 0; i < static_cast<int>(kSaveSlots); ++i) {
        if (!slotOk(file, i)) break;
        const std::size_t b = slotBase(i);
        std::string have;
        for (std::size_t k = 0; k < 32; ++k) {
            const auto c = static_cast<unsigned char>(file[b + k]);
            if (!c) break;
            have.push_back(static_cast<char>(c));
        }
        if (!have.empty() && have == name) { file[b] = std::byte{0}; ++n; }
    }
    return n;
}

std::vector<std::byte> thumbFromRgb565(std::span<const std::uint16_t> px,
                                       int w, int h) {
    std::vector<std::byte> out(kSaveShot, std::byte{0});
    for (int y = 0; y < kThumbH; ++y) {
        for (int x = 0; x < kThumbW; ++x) {
            // Nearest-neighbour down to 128 x 96 - the engine gets its 128 x 96
            // from the DEVICE, a blit into a rect that size, so the sampling is
            // the driver's and has no reachable tier (`docs/PORTING.md` B).
            std::uint16_t v = 0;
            if (w > 0 && h > 0) {
                const int sx = x * w / kThumbW, sy = y * h / kThumbH;
                const auto i = static_cast<std::size_t>(sy) * static_cast<std::size_t>(w) +
                               static_cast<std::size_t>(sx);
                if (i < px.size()) v = px[i];
            }
            const int r = (v >> 11) & 0x1F, g = (v >> 5) & 0x3F, b = v & 0x1F;
            const auto o = static_cast<std::uint16_t>((r << 10) | ((g >> 1) << 5) | b);
            const std::size_t k = 2 * (static_cast<std::size_t>(y) * kThumbW +
                                       static_cast<std::size_t>(x));
            out[k]     = static_cast<std::byte>(o & 0xFF);
            out[k + 1] = static_cast<std::byte>(o >> 8);
        }
    }
    return out;
}

namespace {
// The 128x96 picture out of `file` at `b`, X1R5G5B5 to RGB565.
std::vector<std::uint16_t> thumbFrom(std::span<const std::byte> file, std::size_t b) {
    std::vector<std::uint16_t> out;
    if (b + kSaveShot > file.size()) return out;
    out.resize(static_cast<std::size_t>(kThumbW) * kThumbH);
    for (std::size_t i = 0; i < out.size(); ++i) {
        // stored X1 R5 G5 B5 (GAME_STATE 8b); the display is RGB565, so only
        // green changes width
        const auto lo = static_cast<unsigned>(file[b + 2 * i]);
        const auto hi = static_cast<unsigned>(file[b + 2 * i + 1]);
        const unsigned v = lo | (hi << 8);
        const unsigned r = (v >> 10) & 0x1F, g = (v >> 5) & 0x1F, bl = v & 0x1F;
        out[i] = static_cast<std::uint16_t>((r << 11) | ((g << 1) << 5) | bl);
    }
    return out;
}
}  // namespace

std::vector<std::uint16_t> readSaveThumb(std::span<const std::byte> file, int slot) {
    if (slot < 0 || slot >= static_cast<int>(kSaveSlots)) return {};
    return thumbFrom(file, slotBase(slot) + kSaveSlotDb + kGameDbSize);
}

std::vector<std::uint16_t> readSaveThumbAt(const std::string& path, int slot) {
    if (slot < 0 || slot >= static_cast<int>(kSaveSlots)) return {};
    return thumbFrom(readSaveBytes(path, slotBase(slot) + kSaveSlotDb + kGameDbSize, kSaveShot), 0);
}

std::vector<std::byte> readSaveFile(const std::string& writablePath,
                                    const std::string& shippedPath,
                                    std::string* usedPath) {
    auto d = DataFs::readPath(writablePath);
    if (!d.empty()) {
        if (usedPath) *usedPath = writablePath;
        return d;
    }
    if (shippedPath.empty()) return d;
    d = DataFs::readPath(shippedPath);
    if (usedPath && !d.empty()) *usedPath = shippedPath;
    return d;
}

std::string saveFileInUse(const std::string& writablePath, const std::string& shippedPath) {
    // `readSaveFile`'s choice, made from the sizes: the writable file once it
    // holds anything
    return shippedPath.empty() || fileSize(writablePath) > 0 ? writablePath : shippedPath;
}

std::vector<std::byte> readSaveBytes(const std::string& path, std::size_t offset, std::size_t n) {
    std::vector<std::byte> out;
    HostFile f;
    if (!f.open(path)) return out;
    out.resize(n);
    out.resize(f.readAt(offset, out.data(), n));
    return out;
}

namespace { std::uint32_t g_saveFileWrites = 0; }
std::uint32_t saveFileWrites() { return g_saveFileWrites; }

bool isGameSavePath(const std::string& path) {
    static const std::string kGameSave = "/IAM/GAMES";
    std::string abs = hostfs::comparablePath(path);
    for (auto& c : abs) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return abs.size() >= kGameSave.size() &&
           abs.compare(abs.size() - kGameSave.size(), kGameSave.size(), kGameSave) == 0;
}

namespace {
// THE ONE FILE of the game tree this port may write, and only a whole save
// over nothing, an empty file or another whole save: a wrong path or a file
// that was cut short is refused, never replaced.
bool mayWriteGameSave(const std::string& path, std::span<const std::byte> file) {
    if (file.size() != kSaveFileSize || !readSettingsBlock(file)) {
        std::fprintf(stderr, "save: refusing to write %s: not a whole save file\n", path.c_str());
        return false;
    }
    const long long there = fileSize(path);
    if (there <= 0) return true;
    if (there == static_cast<long long>(kSaveFileSize) &&
        readSettingsBlock(readSaveBytes(path, 0, kSaveHeader))) return true;
    std::fprintf(stderr, "save: refusing to replace %s: what is there is not a whole save file\n",
                 path.c_str());
    return false;
}
}  // namespace

bool writeSaveFile(const std::string& path, std::span<const std::byte> file) {
    if (isGameSavePath(path) ? !mayWriteGameSave(path, file) : !safeOutputPath(path)) return false;
    ++g_saveFileWrites;                  // before the write: a partial file is changed too
    const auto cut = path.find_last_of("/\\");
    if (cut != std::string::npos) makeDirectories(path.substr(0, cut));
    if (!writeWholeFile(path, file.data(), file.size())) {
        std::fprintf(stderr, "save: cannot write %s\n", path.c_str());
        return false;
    }
    return true;
}

const std::array<const char*, 13>& monthNames() {
    static const std::array<const char*, 13> m = {
        "Aqed", "Nadim", "Andar", "Xenep", "Nevod", "Ganevat", "Osmydep",
        "Qomivo", "Taznevet", "Ustanevat", "Nivat", "Mozkanep", "Primevat"};
    return m;
}

std::string formatDate(int day) {
    // Clock_FormatDate (0x0041E690): three signed `idiv`s, the month name
    // indexed by the second remainder. A negative day - only a damaged or
    // hand-made save carries one, the clock counts up from 52 - makes that
    // remainder negative and the original reads a pointer from BEFORE its
    // name table; the month is folded into 0..12 here instead, and every
    // day >= 0 formats exactly as it did.
    int month = day / kDaysPerMonth % kMonthsPerYear;
    if (month < 0) month += kMonthsPerYear;
    char buf[64];
    std::snprintf(buf, sizeof buf, "%d %s %d",
                  day % kDaysPerMonth + 1,
                  monthNames()[static_cast<std::size_t>(month)],
                  day / kDaysPerMonth / kMonthsPerYear + kYearZero);
    return buf;
}

std::string formatTime(int t) {
    // Integer division throughout, exactly as the formatter at 0x0041E690
    // does it: an hour is 3600000/21, a minute that over 15, a second that
    // over 33 - none of which divide evenly, so a float here drifts.
    const int hour   = kDayUnits / kHoursPerDay;
    const int minute = hour / kMinutesPerHour;
    const int second = minute / kSecondsPerMinute;
    char buf[64];
    std::snprintf(buf, sizeof buf, "%d:%02d:%02d",
                  t / hour, t % hour / minute, t % hour % minute / second);
    return buf;
}

}  // namespace omk
