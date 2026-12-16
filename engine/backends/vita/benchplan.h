// SPDX-License-Identifier: GPL-3.0-or-later
// THE PERFORMANCE SWEEP'S PLAN ON THE VITA (`todo/vita-port.md`, "The bench"):
// one launch takes every reading. `plan.txt` holds one RUN a line - the
// game's extra arguments, `--env NAME=VALUE` for a variable - and each launch
// plays the next line under `--bench`, then closes (or, asked to, restarts).
//
// Where the plan stands is kept A BUILD (`state-<tag>.txt`): two variants
// installed side by side each play the whole plan from the one file. The
// state names the plan's own hash, so an edited plan starts over; deleting
// the state plays the same one again. It moves on BEFORE the run, so a run
// that crashes is skipped by the next launch instead of repeated for ever.
//
// Plain C++ with no Vita call: `verify.py: vita bench plan` compiles it here.
#pragma once

#include <cstdint>
#include <cstdio>
#include <fstream>
#include <string>
#include <utility>
#include <vector>

namespace omkvita {

struct BenchPlan {
    std::vector<std::string> runs;   // the lines, blanks and `#` comments out
    std::uint32_t hash = 0;          // FNV-1a, 32-bit, over them
};

inline BenchPlan readPlan(const std::string& path) {
    constexpr std::uint32_t kBasis = 2166136261u, kPrime = 16777619u;
    BenchPlan p;
    p.hash = kBasis;
    std::ifstream in{path};
    std::string line;
    while (std::getline(in, line)) {
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
        if (line.empty() || line[0] == '#') continue;
        for (const char c : line + "\n") p.hash = (p.hash ^ static_cast<unsigned char>(c)) * kPrime;
        p.runs.push_back(line);
    }
    return p;
}

// -> the run this launch plays, or -1: no plan, or this one played through
inline int nextRun(const BenchPlan& p, const std::string& statePath) {
    unsigned hash = 0;
    int next = 0;
    if (std::FILE* f = std::fopen(statePath.c_str(), "r")) {
        if (std::fscanf(f, "%x %d", &hash, &next) != 2 || hash != p.hash || next < 0) next = 0;
        std::fclose(f);
    }
    return next < static_cast<int>(p.runs.size()) ? next : -1;
}

// false: the card refused it - the caller must not start itself again, or the
// same run would play for ever
inline bool writeNext(const BenchPlan& p, const std::string& statePath, int next) {
    std::FILE* f = std::fopen(statePath.c_str(), "w");
    if (!f) return false;
    const bool wrote = std::fprintf(f, "%08x %d\n", static_cast<unsigned>(p.hash), next) > 0;
    return std::fclose(f) == 0 && wrote;
}

using EnvWord = std::pair<std::string, std::string>;

// `NAME=VALUE` cut at its first `=`; false when it has none
inline bool envWord(const std::string& kv, EnvWord& out) {
    const auto eq = kv.find('=');
    if (eq == std::string::npos || eq == 0) return false;
    out = {kv.substr(0, eq), kv.substr(eq + 1)};
    return true;
}

// a run's words: its arguments, and its `--env` pairs apart
inline void splitRun(const std::string& line, std::vector<std::string>& args, std::vector<EnvWord>& env) {
    std::vector<std::string> words;
    std::string word;
    for (const char c : line + " ") {
        if (c != ' ') { word += c; continue; }
        if (!word.empty()) words.push_back(word);
        word.clear();
    }
    for (std::size_t w = 0; w < words.size(); ++w) {
        EnvWord kv;
        if (words[w] == "--env" && w + 1 < words.size()) {
            if (envWord(words[++w], kv)) env.push_back(kv);
            continue;
        }
        args.push_back(words[w]);
    }
}

}  // namespace omkvita
