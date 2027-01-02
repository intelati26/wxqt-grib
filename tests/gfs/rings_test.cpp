// Range rings and the scale bar (MapMeasure). No network.
#include <cmath>
#include <cstdio>
#include <QApplication>
#include <QImage>
#include <QPainter>
#include "mapkit/MapMeasure.h"

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); failures++; } } while (0)
static bool near(double a, double b, double within) { return std::abs(a - b) <= within; }

int main(int argc, char ** argv) {
    QApplication app{argc, argv};
    const MapMeasure::Point center{40.0, -100.0, 0};
    for (const double way : {0.0, 90.0, 200.0}) {
        const auto p = MapMeasure::destination(center, way, 150.0);
        CHECK(near(MapMeasure::kilometers(center, p), 150.0, 0.001));
        CHECK(near(MapMeasure::bearing(center, p), way, 0.001));
    }
    CHECK(MapMeasure::ringRadii(true) == (std::vector<int>{25, 50, 100, 150}));
    CHECK(MapMeasure::ringRadii(false) == (std::vector<int>{50, 100, 150, 250}));

    const auto km = MapMeasure::scaleBar(1.0, 140.0, false);   // one km a pixel, 140 pixels of room: 100 km
    CHECK(km.label == "100 km" && near(km.pixels, 100.0, 1e-9));
    const auto miles = MapMeasure::scaleBar(1.609344, 140.0, true);
    CHECK(miles.label == "100 mi" && near(miles.pixels, 100.0, 1e-9));
    CHECK(MapMeasure::scaleBar(0.03, 140.0, false).label == "2 km");
    CHECK(MapMeasure::scaleBar(0.005, 140.0, false).label == "0.5 km");
    CHECK(MapMeasure::scaleBar(40.0, 140.0, false).label == "5000 km");
    CHECK(MapMeasure::scaleBar(0.0, 140.0, false).pixels == 0.0);

    // one degree is 100 pixels, the center in the middle: the 100 mile ring crosses the north side 1.447 degrees up
    const auto toMap = [] (double lat, double lon) { return QPointF{(lon + 103.0) * 100.0, (43.0 - lat) * 100.0}; };
    QImage image{600, 600, QImage::Format_RGB32};
    image.fill(Qt::black);
    {
        QPainter p{&image};
        MapMeasure::drawRings(p, toMap, center, true, 1.0);
    }
    const auto lit = [&image] (int x, int y) { for (int d = -1; d <= 1; d++) { if (QColor{image.pixel(x, y + d)}.red() > 100) { return true; } } return false; };
    CHECK(lit(300, 155));    // 100 miles north of the center (y 300)
    CHECK(!lit(300, 120));   // between the 100 and the 150 mile rings
    CHECK(lit(300, 83));     // 150 miles

    if (failures == 0) {
        std::printf("rings: all ok\n");
    }
    return failures == 0 ? 0 : 1;
}
