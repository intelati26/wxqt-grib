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
        // a model whose fields come every third hour: the hours between have no run, and the next run is three hours on
        for (const char * day : {"20261201", "20261202", "20261203"}) {
            for (const char * hour : {"00", "03", "06", "09", "12", "15", "18", "21"}) {
                RunSchedule::record("U", std::string{day} + hour, 75);
            }
        }
        CHECK(RunSchedule::runsAt("U", 9) && !RunSchedule::runsAt("U", 10) && !RunSchedule::runsAt("U", 11));
        CHECK(RunSchedule::runsAt("T", 6) && RunSchedule::runsAt("none", 5));
        const long long nine = 1796288400LL / 86400 * 86400 + 9 * 3600;
        const auto clock = [] (long long t) { return std::to_string(t % 86400 / 60); };
        const auto next = RunSchedule::next("U", 1, nine, nine + 4 * 3600);
        CHECK(next.run == nine + 3 * 3600 && next.expected == next.run + 75 * 60 && next.late == next.run + 90 * 60);
        CHECK(RunSchedule::text(next, next.run + 50 * 60, clock) == "12Z run in ~25 min (usually 795)");
        CHECK(RunSchedule::text(next, next.run - 60 * 60, clock) == "12Z run in ~2 h 15 min (usually 795)");
        CHECK(RunSchedule::text(next, next.run + 80 * 60, clock) == "12Z run due any minute (usually 795)");
        CHECK(RunSchedule::text(next, next.run + 90 * 60, clock) == "12Z run late: nothing yet (due by 810)");
        CHECK(RunSchedule::next("U", 1, nine, nine + 4 * 86400).run == 0);     // the model has stopped
        CHECK(RunSchedule::next("none", 6, nine, nine).run == 0 && RunSchedule::text({}, nine, clock).empty());
        std::remove(RunSchedule::file().c_str());
    }
    std::printf(failed == 0 ? "all run schedule tests passed\n" : "%d FAILED\n", failed);
    return failed == 0 ? 0 : 1;
}
