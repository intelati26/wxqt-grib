// The named points and baselines of the map (MapMarks). No network.
#include "mapkit/MapMarks.h"
#include <cstdio>

static int failures = 0;
#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); failures++; } } while (0)

int main() {
    std::vector<MapMarks::Mark> marks;
    CHECK(MapMarks::add(marks, false, {36.0, -94.0, 0}) == 0);
    CHECK(MapMarks::add(marks, true, {35.0, -100.0, 0}, {35.0, -90.0, 0}) == 1);
    CHECK(MapMarks::add(marks, false, {40.0, -80.0, 0}) == 2);
    CHECK(marks[0].name() == "Point A" && marks[1].name() == "Baseline A-A'" && marks[2].name() == "Point B");
    // the first letter free is taken again
    marks.erase(marks.begin());
    CHECK(MapMarks::add(marks, false, {36.0, -94.0, 0}) == 2 && marks[2].letter == 'A');
    // ten of a kind
    for (int i = 0; i < 8; i++) {
        CHECK(MapMarks::add(marks, false, {10.0 + i, 0.0, 0}).has_value());
    }
    CHECK(!MapMarks::add(marks, false, {0.0, 0.0, 0}).has_value());
    CHECK(MapMarks::add(marks, true, {1.0, 1.0, 0}, {2.0, 2.0, 0}).has_value());

    // what is under a press: either end of a baseline, the nearest of two, nothing far off
    const auto end = MapMarks::near(marks, {35.01, -90.0, 0}, 20.0);
    CHECK(end && end->mark == 0 && end->end == 1);
    const auto first = MapMarks::near(marks, {35.0, -100.01, 0}, 20.0);
    CHECK(first && first->end == 0);
    CHECK(!MapMarks::near(marks, {35.0, -95.0, 0}, 20.0));   // the middle of the line is no end
    CHECK(MapMarks::near(marks, {36.0, -94.0, 0}, 5000.0)->mark == 2);
    MapMarks::move(marks, *end, {33.0, -91.0, 0});
    CHECK(marks[0].b.lat == 33.0 && marks[0].b.lon == -91.0 && marks[0].a.lat == 35.0);

    // kept as text and read back
    const auto back = MapMarks::fromText(MapMarks::toText(marks));
    CHECK(back.size() == marks.size());
    CHECK(back[0].line && back[0].letter == 'A' && back[0].b.lat == 33.0 && back[1].name() == marks[1].name() && back[2].a.lon == -94.0);
    CHECK(MapMarks::fromText("point K 1 2\npoint A 99 2\npoint A x 2\nline A 1 2\ndot A 1 2\n\npoint AB 1 2").empty());

    if (failures == 0) {
        std::printf("marks: all ok\n");
    }
    return failures == 0 ? 0 : 1;
}
