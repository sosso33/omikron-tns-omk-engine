// SPDX-License-Identifier: GPL-3.0-or-later
// `benchplan.h` on the host (`verify.py: engine: vita bench plan`): the only
// argument is a folder to write in.
#include "benchplan.h"

#include <cstdio>
#include <string>
#include <vector>

namespace {
int g_bad = 0;
void is(const char* what, bool ok) {
    std::printf("case %s: %s\n", what, ok ? "OK" : "BAD");
    g_bad += ok ? 0 : 1;
}
void write(const std::string& path, const char* text) {
    if (std::FILE* f = std::fopen(path.c_str(), "w")) {
        std::fputs(text, f);
        std::fclose(f);
    }
}
// launches until the plan has no more, each moving the state on as
// `vita_main.cpp` does; stopped at ten
std::vector<int> launches(const omkvita::BenchPlan& p, const std::string& state) {
    std::vector<int> played;
    for (int k = 0; k < 10; ++k) {
        const int run = omkvita::nextRun(p, state);
        if (run < 0) break;
        played.push_back(run);
        if (!omkvita::writeNext(p, state, run + 1)) break;
    }
    return played;
}
}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    const std::string dir = argv[1], plan = dir + "/plan.txt", a = dir + "/state-a.txt", b = dir + "/state-b.txt";
    const std::vector<int> all = {0, 1, 2};
    is("no plan", omkvita::nextRun(omkvita::readPlan(plan), a) == -1);
    write(plan, "# a comment\r\n\r\n--area 0\r\n--area 101 --env OMK_X=1=2\n\n--sneak \n");
    const omkvita::BenchPlan p = omkvita::readPlan(plan);
    is("each line once, then the game", p.runs.size() == 3 && launches(p, a) == all && omkvita::nextRun(p, a) == -1);
    is("another build's state is its own", launches(p, b) == all);
    write(plan, "--area 0\n--area 101\n--sneak\n");
    is("an edited plan starts over", launches(omkvita::readPlan(plan), a) == all);
    write(a, "garbage");
    is("a garbled state starts over", omkvita::nextRun(p, a) == 0);
    is("an unwritable state is said", !omkvita::writeNext(p, dir + "/absent/state.txt", 1));
    std::vector<std::string> args;
    std::vector<omkvita::EnvWord> env;
    omkvita::splitRun(p.runs[1], args, env);
    is("a line's words", args == std::vector<std::string>{"--area", "101"} && env.size() == 1 &&
                         env[0].first == "OMK_X" && env[0].second == "1=2");
    std::printf("failures %d\n", g_bad);
    return g_bad ? 1 : 0;
}
