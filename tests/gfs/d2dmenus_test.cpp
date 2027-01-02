// The map's data menus (D2dMenus): every layer the map offers is under one of the headings. No network.
#include <algorithm>
#include <cstdio>
#include <QApplication>
#include <QSettings>
#include "mapkit/D2dMenus.h"
#include "mapkit/MapLayer.h"
#include "util/MyApplication.h"

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); failures++; } } while (0)

int main(int argc, char ** argv) {
    QApplication app{argc, argv};
    MyApplication::preferences = new QSettings{"/tmp/wxqt_d2dmenus_test_prefs.ini", QSettings::IniFormat};
    const auto& names = D2dMenus::names();
    for (const auto& layer : MapCatalog::makeLayers()) {
        const auto menu = D2dMenus::menuOf(layer->id());
        if (std::find(names.begin(), names.end(), menu) == names.end()) {
            std::printf("FAIL no heading takes %s\n", layer->id().c_str());
            failures++;
        }
    }
    CHECK(D2dMenus::menuOf("radar/mrms-hail") == "MRMS");
    CHECK(D2dMenus::menuOf("radar/composite-history") == "Radar");
    CHECK(D2dMenus::menuOf("obs/upper-air") == "Upper Air");
    CHECK(D2dMenus::menuOf("obs/airports") == "Surface");
    CHECK(D2dMenus::menuOf("background/tiles") == "Maps");
    CHECK(D2dMenus::menuOf("nothing/here").empty());
    if (failures == 0) {
        std::printf("d2dmenus: all ok\n");
    }
    return failures == 0 ? 0 : 1;
}
