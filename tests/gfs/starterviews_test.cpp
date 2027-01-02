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
    CHECK(problems.empty() && views.size() == 11);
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
    CHECK(all.size() == 12 && all[2].id == "winter" && all[2].label == "Mine" && all[11].id == "new");
    problems.clear();
    dropMissing(all[2], problems);
    CHECK(problems.size() == 1 && all[2].charts[0].panes.size() == 2);
    // kept from a screen: a map, then charts added to it, then the same charts again
    View map;
    map.layers = {"radar/mrms", "obs/airports"};
    map.mapArea = "BOX:-100.000,30.000,-90.000,40.000";
    auto kept = withPart({}, "  My  storm\n", map);
    CHECK(kept.id == "my-my-storm" && kept.label == "My storm" && kept.area == map.mapArea && kept.layers.size() == 2);
    View charts;
    charts.area = "CONUS";
    charts.hours = 30;
    charts.charts = {{"Charts (GFS1)", {{"GFS1", "precip_type"}, {"GFS1", "500_vort_ht"}}}};
    kept = withPart({kept}, "my storm", charts);
    CHECK(kept.id == "my-my-storm" && kept.area == "CONUS" && kept.mapArea == map.mapArea && kept.hours == 30 && kept.charts.size() == 1);
    CHECK(withPart({kept}, "My storm", charts).charts.size() == 1);
    auto others = charts;
    others.charts[0].panes.pop_back();
    CHECK(withPart({kept}, "My storm", others).charts.back().name == "Charts (GFS1) 2");
    CHECK(withPart({kept}, "winter", map).id == "my-winter");   // never in the place of one of the program's
    CHECK(withPart({kept}, "My-storm", map).id == "my-my-storm-2");   // another name, the same id
    problems.clear();
    const auto back = parse(format(kept), problems);
    CHECK(problems.empty() && back.size() == 1 && format(back[0]) == format(kept));
    auto checked = kept;
    dropMissing(checked, problems);
    CHECK(problems.empty() && checked.area == "CONUS" && checked.mapArea == map.mapArea);
    // put in a text: the rest and the comments are left as they were
    const std::string text = "# top\n\n[a]\nlabel = A\n\n[my-my-storm]\nlabel = old\n# why\nlayers = x/y\n\n[b]\nlabel = B\n";
    CHECK(put(text, kept) == "# top\n\n[a]\nlabel = A\n\n" + format(kept) + "# why\n\n[b]\nlabel = B\n");
    CHECK(put("", kept) == format(kept) && put("# top\n", kept) == "# top\n\n" + format(kept));
    CHECK(put(put(text, kept), kept) == put(text, kept));
    // areas
    CHECK(placeKm("place") == 600.0 && placeKm("place 300") == 300.0 && placeKm("place 9") == 100.0 && placeKm("CONUS") == 0.0 && placeKm("places") == 0.0);
    std::printf(failures == 0 ? "OK\n" : "FAILED: %d\n", failures);
    return failures == 0 ? 0 : 1;
}
