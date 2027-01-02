// Which run and hour each frame is (LoadModes). No network.
#include "mapkit/LoadModes.h"
#include <cstdio>
#include <QTimeZone>

static int failures = 0;
#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); failures++; } } while (0)

static QDateTime at(int day, int hour) { return QDateTime{QDate{2027, 1, day}, QTime{hour, 0}, QTimeZone::utc()}; }

int main() {
    // hourly to 18 in every run, to 48 in the 00, 06, 12 and 18Z runs
    const auto hoursOf = [] (const QDateTime& run) {
        std::vector<int> hours;
        for (int h = 0; h <= (run.time().hour() % 6 == 0 ? 48 : 18); h++) {
            hours.push_back(h);
        }
        return hours;
    };
    const auto dprog = LoadModes::frames(LoadModes::Dprog, at(2, 12), 6, hoursOf, at(3, 18), 4);
    CHECK(dprog.size() == 4);
    CHECK(dprog.back().run == at(2, 12) && dprog.back().hour == 30);
    CHECK(dprog.front().run == at(1, 18) && dprog.front().hour == 48);
    for (const auto& frame : dprog) {
        CHECK(frame.run.addSecs(frame.hour * 3600LL) == at(3, 18));
    }
    // runs that do not reach the valid time are passed over, and runs newer than it
    const auto far = LoadModes::frames(LoadModes::Dprog, at(2, 13), 1, hoursOf, at(3, 18), 3);
    CHECK(far.size() == 3 && far.back().run == at(2, 12) && far.front().run == at(2, 0));
    const auto past = LoadModes::frames(LoadModes::Dprog, at(2, 12), 6, hoursOf, at(2, 0), 12);
    CHECK(!past.empty() && past.back().run == at(2, 0) && past.back().hour == 0);
    CHECK(LoadModes::frames(LoadModes::Dprog, at(2, 12), 6, hoursOf, at(9, 0)).empty());

    const auto analyses = LoadModes::frames(LoadModes::Analyses, at(2, 12), 6, hoursOf, {}, 3);
    CHECK(analyses.size() == 3 && analyses.front().run == at(2, 0) && analyses.back().run == at(2, 12) && analyses.back().hour == 0);
    const auto noZero = LoadModes::frames(LoadModes::Analyses, at(2, 12), 6, [] (const QDateTime&) { return std::vector<int>{6, 12}; }, {});
    CHECK(noZero.empty());

    CHECK(LoadModes::frames(LoadModes::Latest, at(2, 12), 6, hoursOf, at(3, 0)).empty());
    CHECK(LoadModes::frames(LoadModes::Previous, at(2, 12), 6, hoursOf, at(3, 0)).empty());
    CHECK(LoadModes::frames(LoadModes::Dprog, at(2, 12), 0, hoursOf, at(3, 0)).empty());

    if (failures == 0) {
        std::printf("loadmodes: all ok\n");
    }
    return failures == 0 ? 0 : 1;
}
