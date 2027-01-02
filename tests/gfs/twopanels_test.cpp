// Two panels (MapView::setPanes), and what D2dMenus says of panels and menu titles. No network.
#include <cmath>
#include <cstdio>
#include <QApplication>
#include <QSettings>
#include "radar/RadarSites.h"
#include "mapkit/D2dMenus.h"
#include "radar/MapView.h"
#include "radar/MapWidget.h"
#include "settings/RadarPreferences.h"
#include "settings/Location.h"
#include "settings/UIPreferences.h"
#include "settings/UtilityStorePreferences.h"
#include "util/MyApplication.h"

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); failures++; } } while (0)

int main(int argc, char ** argv) {
    QApplication app{argc, argv};
    MyApplication::preferences = new QSettings{"/tmp/wxqt_twopanels_test_prefs.ini", QSettings::IniFormat};
    // the parts of the program's start that a map needs, on the test's own settings
    UtilityStorePreferences::setDefaults();
    RadarSites::initialize();
    Location::refresh();
    RadarPreferences::initialize();
    UIPreferences::initialize();
    MapView view{nullptr, 600};
    view.map()->setFixedSize(800, 600);   // (a new view is a fixed square)
    view.showRegion(20.0, 55.0, -127.0, -65.0);
    const auto whole = view.toLatLon(QPointF{400.0, 300.0});   // the middle of the one map
    view.setPanes(2);
    CHECK(view.panes() == 2 && view.split() && view.pixelWidth() == 400 && view.pixelHeight() == 600);
    CHECK(view.paneAt(QPointF{10.0, 500.0}) == 1 && view.paneAt(QPointF{410.0, 500.0}) == 2);
    CHECK(view.paneOrigin(2) == QPointF(400.0, 0.0) && view.paneOrigin(3) == QPointF(0.0, 0.0));
    const auto middle = view.toLatLon(QPointF{200.0, 300.0});   // a panel's middle is the middle still
    CHECK(std::abs(middle.first - whole.first) < 1e-6 && std::abs(middle.second - whole.second) < 1e-6);
    view.setPanes(4);
    CHECK(view.panes() == 4 && std::abs(view.toLatLon(QPointF{200.0, 150.0}).first - whole.first) < 1e-6);
    view.setPanes(2);
    view.setPanes(1);
    CHECK(!view.split() && std::abs(view.toLatLon(QPointF{400.0, 300.0}).first - whole.first) < 1e-6);
    view.setPanes(3);
    CHECK(view.panes() == 1);

    CHECK(D2dMenus::paneShown(1, 2) == 1 && D2dMenus::paneShown(2, 2) == 2 && D2dMenus::paneShown(3, 2) == 1 && D2dMenus::paneShown(4, 2) == 2 && D2dMenus::paneShown(3, 4) == 3);
    const std::map<std::string, int> panes{{"obs/airports", 2}, {"radar/mrms", 1}};
    CHECK(D2dMenus::panesText(panes) == "obs/airports=2;radar/mrms=1;");
    CHECK(D2dMenus::panesFrom(D2dMenus::panesText(panes)) == panes);
    CHECK(D2dMenus::panesFrom("a=0;b=5;c=12;=1;d;e=3").size() == 1);
    CHECK(D2dMenus::sectionOf("radar/mrms-rotation") == "Hail and rotation" && D2dMenus::sectionOf("obs/airports") == "Observations" && D2dMenus::sectionOf("obs/upper-air").empty());

    if (failures == 0) {
        std::printf("twopanels: all ok\n");
    }
    return failures == 0 ? 0 : 1;
}
