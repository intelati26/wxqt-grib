// Tests of the starter views: the text format, the person's views over the built-in ones, and that every area, chart and map layer the built-in views name exists.
#include <algorithm>
#include <cstdio>
#include <QApplication>
#include <QSettings>
#include "mapkit/MapLayer.h"
#include "util/MyApplication.h"
#include "views/StarterViews.h"

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); failures++; } } while (0)

int main(int argc, char ** argv) {
    QApplication app{argc, argv};
    MyApplication::preferences = new QSettings{"/tmp/wxqt_starterviews_test_prefs.ini", QSettings::IniFormat};
    using namespace StarterViews;
    std::vector<std::string> problems;
    // the built-in ones: nothing missing
    auto views = parse(builtInText(), problems);
    CHECK(problems.empty() && views.size() == 8);
    std::vector<std::string> ids;
    for (const auto& layer : MapCatalog::makeLayers()) {
        ids.push_back(layer->id());
    }
    for (auto& view : views) {
        CHECK(!view.label.empty() && !view.note.empty() && (!view.layers.empty() || !view.charts.empty()));
        dropMissing(view, problems);
        for (const auto& id : view.layers) {
            if (std::find(ids.begin(), ids.end(), id) == ids.end()) {
                std::printf("FAIL %s: no layer %s\n", view.id.c_str(), id.c_str());
                failures++;
            }
        }
    }
    for (const auto& problem : problems) {
        std::printf("FAIL %s\n", problem.c_str());
        failures++;
    }
    // the format
    problems.clear();
    const auto own = parse("# mine\nstray = 1\n[winter]\nlabel = Mine\narea = place 300\nhours = 900\ncharts = A | GFS1:precip_type, bad, GFS1:nope, GFS1:500_vort_ht\nodd = 2\n[new]\nlayers = a/b , c/d\n[\nnote = lost\n", problems);
    CHECK(own.size() == 2 && own[0].label == "Mine" && own[0].hours == 0 && own[0].charts.size() == 1 && own[0].charts[0].name == "A" && own[0].charts[0].panes.size() == 3);
    CHECK(own[1].label == "new" && own[1].layers == (std::vector<std::string>{"a/b", "c/d"}) && own[1].note.empty());
    CHECK(problems.size() == 6);   // stray, hours, bad, odd, [, lost
    // over the built-in ones
    auto all = merged(views, own);
    CHECK(all.size() == 9 && all[2].id == "winter" && all[2].label == "Mine" && all[8].id == "new");
    problems.clear();
    dropMissing(all[2], problems);
    CHECK(problems.size() == 1 && all[2].charts[0].panes.size() == 2);
    // areas
    CHECK(placeKm("place") == 600.0 && placeKm("place 300") == 300.0 && placeKm("place 9") == 100.0 && placeKm("CONUS") == 0.0 && placeKm("places") == 0.0);
    std::printf(failures == 0 ? "OK\n" : "FAILED: %d\n", failures);
    return failures == 0 ? 0 : 1;
}
