// The map in four panels (MapView::setSplit): a panel's size, which panel a pixel is in, and that the same pixel of every panel is the same place. No network.
#include <cmath>
#include <cstdio>
#include <QApplication>
#include <QSettings>
#include "radar/RadarSites.h"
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
    MyApplication::preferences = new QSettings{"/tmp/wxqt_panels_test_prefs.ini", QSettings::IniFormat};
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
    CHECK(!view.split() && view.paneAt(QPointF{700.0, 500.0}) == 0 && view.pixelWidth() == 800 && view.pixelHeight() == 600);

    view.setSplit(true);
    CHECK(view.split() && view.pixelWidth() == 400 && view.pixelHeight() == 300);
    CHECK(view.paneAt(QPointF{10.0, 10.0}) == 1 && view.paneAt(QPointF{410.0, 10.0}) == 2 && view.paneAt(QPointF{10.0, 310.0}) == 3 && view.paneAt(QPointF{410.0, 310.0}) == 4);
    CHECK(view.paneOrigin(1) == QPointF(0.0, 0.0) && view.paneOrigin(4) == QPointF(400.0, 300.0) && view.paneOrigin(0) == QPointF(0.0, 0.0));
    CHECK(view.inPane(QPointF{410.0, 310.0}) == QPointF(10.0, 10.0));
    // a panel shows what the one map showed: its middle is that middle
    const auto middle = view.toLatLon(QPointF{200.0, 150.0});
    CHECK(std::abs(middle.first - whole.first) < 1e-6 && std::abs(middle.second - whole.second) < 1e-6);
    for (int pane = 1; pane <= 4; pane++) {
        const auto place = view.toLatLon(view.inPane(view.paneOrigin(pane) + QPointF{123.0, 77.0}));
        CHECK(place == view.toLatLon(QPointF{123.0, 77.0}));
    }

    view.setSplit(false);
    CHECK(view.pixelWidth() == 800 && view.toLatLon(QPointF{400.0, 300.0}) == whole);

    if (failures == 0) {
        std::printf("panels: all ok\n");
    }
    return failures == 0 ? 0 : 1;
}
