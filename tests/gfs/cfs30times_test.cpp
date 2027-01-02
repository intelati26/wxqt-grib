// The top right of a CFS30 chart: the days its mean covers and the newest run that is in it, not the run the chart was asked for.
#include <cstdio>
#include <QDate>
#include "gfs/Cfs30Loader.h"

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); failures++; } } while (0)

int main() {
    const QDate today{2027, 1, 1};
    CHECK(Cfs30Loader::times("4 runs, 12-31 06z to 01-01 00z", 168, today) == "Sat 2027-01-02 to Fri 2027-01-08   Newest run 01-01 00z");
    CHECK(Cfs30Loader::times("4 runs, 12-31 06z to 01-01 00z", 720, today) == "Sat 2027-01-02 to Sun 2027-01-31   Newest run 01-01 00z");
    CHECK(Cfs30Loader::times("", 168, today).isEmpty());   // a result kept from before the runs were named: the run and valid time stay
    std::printf(failures ? "%d FAILED\n" : "all ok\n", failures);
    return failures ? 1 : 0;
}
