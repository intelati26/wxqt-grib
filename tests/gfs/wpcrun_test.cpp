// Tests of which run of the WPC probabilistic precipitation portal is used while the newest one is still being posted (WpcPppLoader::wholeRun).
#include <cstdio>
#include <set>
#include "gfs/WpcPppLoader.h"

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); failures++; } } while (0)

int main() {
    const auto used = [] (const GfsData::Run& newest, const std::set<std::string>& whole) {
        return WpcPppLoader::wholeRun(newest, [&whole] (const GfsData::Run& run) { return whole.count(run.id()) != 0; }).id();
    };
    CHECK(used({"20261229", "16"}, {"2026122916", "2026122915"}) == "2026122916");   // all of it is there
    CHECK(used({"20261229", "16"}, {"2026122915"}) == "2026122915");                 // part way out: the hour before
    CHECK(used({"20261229", "00"}, {"2026122823"}) == "2026122823");                 // over midnight
    CHECK(used({"20270101", "00"}, {"2026123123"}) == "2026123123");                 // and the year
    CHECK(used({"20261229", "16"}, {}) == "2026122916");                             // neither can be seen to be whole (no listing): the newest, as before
    CHECK(used({"20261229", "16"}, {"2026122914"}) == "2026122916");                 // no further back than an hour
    std::printf(failures == 0 ? "OK\n" : "FAILED: %d\n", failures);
    return failures == 0 ? 0 : 1;
}
