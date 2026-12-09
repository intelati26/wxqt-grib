// RunSchedule: the typical and the late time of a model's runs from the minutes seen, and what is kept
#include <cstdio>
#include <cstdlib>
#include <QStandardPaths>
#include "gfs/RunSchedule.h"

static int failed = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAILED: %s (line %d)\n", #c, __LINE__); failed++; } } while (0)

int main() {
    QStandardPaths::setTestModeEnabled(true);
    {   // the median and the 90th percentile: a late run does not move the typical time, and shows in the late end
        const auto e = RunSchedule::of({212, 213, 214, 213, 228, 212, 215, 213, 214, 216});
        CHECK(e.typical == 214);
        CHECK(e.late == 228);
        CHECK(RunSchedule::of({}).typical == -1);
        CHECK(RunSchedule::of({40}).typical == 40 && RunSchedule::of({40}).late == 40);
    }
    {   // by the hour of the day when three runs of that hour are known, else by all of the model's runs
        std::remove(RunSchedule::file().c_str());
        RunSchedule::record("T", "2026120100", 200);
        RunSchedule::record("T", "2026120106", 210);
        CHECK(RunSchedule::expected("T", 0).typical == -1);   // (two runs: not enough to say)
        RunSchedule::record("T", "2026120200", 202);
        RunSchedule::record("T", "2026120300", 204);
        RunSchedule::record("T", "2026120206", 500);
        CHECK(RunSchedule::expected("T", 0).typical == 202);   // the 00Z runs alone
        CHECK(RunSchedule::expected("T", 12).typical == 204);  // no 12Z runs: all five (median)
        CHECK(RunSchedule::known("T", "2026120206") && !RunSchedule::known("T", "2026120306"));
        RunSchedule::record("T", "2026120400", -5);            // (a time before the run: not kept)
        RunSchedule::record("T", "2026120400", 99999);
        CHECK(!RunSchedule::known("T", "2026120400"));
        std::remove(RunSchedule::file().c_str());
    }
    std::printf(failed == 0 ? "all run schedule tests passed\n" : "%d FAILED\n", failed);
    return failed == 0 ? 0 : 1;
}
