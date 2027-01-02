// The map's measuring line (MapMeasure): distance, bearing, speed from two times, arrival at a third place, and the line on the map. No network.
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
    using MapMeasure::Point;
    const long t0 = 1800000000;
    const Point a{0.0, 0.0, t0}, north{1.0, 0.0, t0}, east{0.0, 1.0, t0 + 3600};
    CHECK(near(MapMeasure::kilometers(a, north), 111.19, 0.05));
    CHECK(near(MapMeasure::bearing(a, north), 0.0, 0.01));
    CHECK(near(MapMeasure::bearing(a, east), 90.0, 0.01));
    CHECK(near(MapMeasure::bearing(east, a), 270.0, 0.01));
    CHECK(MapMeasure::compass(0.0) == "N");
    CHECK(MapMeasure::compass(67.5) == "ENE");
    CHECK(MapMeasure::compass(355.0) == "N");

    const auto moving = MapMeasure::motion(a, east);
    CHECK(moving && near(moving->kmh, 111.19, 0.05) && near(moving->toward, 90.0, 0.01));
    const auto reversed = MapMeasure::motion(east, a);   // picked the other way round: the times say which was first
    CHECK(reversed && near(reversed->toward, 90.0, 0.01));
    CHECK(!MapMeasure::motion(a, north));                        // one time
    CHECK(!MapMeasure::motion(a, Point{0.0, 1.0, 0}));           // a time not known
    CHECK(!MapMeasure::motion(a, Point{0.0, 0.0, t0 + 3600}));   // has not moved

    // one more degree east, a little to the side: an hour after the later end
    const auto ahead = MapMeasure::arrival(*moving, Point{0.1, 2.0, 0});
    CHECK(ahead && std::abs(ahead->time - (t0 + 7200)) < 10 && near(ahead->offTrackKm, 11.12, 0.05));
    CHECK(!MapMeasure::arrival(*moving, Point{0.0, 0.5, 0}));   // behind it

    CHECK(MapMeasure::describe(a, north, false) == QString::fromUtf8("111 km (69 mi), 000\xC2\xB0 (N)"));
    CHECK(MapMeasure::describe(a, north, true) == QString::fromUtf8("69 mi (111 km), 000\xC2\xB0 (N)"));
    CHECK(MapMeasure::describe(a, east, true).endsWith("moving E at 69 mph (60 kt), over 60 min"));
    CHECK(MapMeasure::describeArrival(*moving, Point{0.0, 0.5, 0}, true) == "behind it: already past");
    CHECK(MapMeasure::describeArrival(*moving, Point{0.0, 2.0, 0}, true).startsWith("arrives "));

    // one degree is 100 pixels
    const auto toMap = [] (double lat, double lon) { return QPointF{(lon + 100.0) * 100.0, (40.0 - lat) * 100.0}; };
    const Point from{39.0, -99.5, t0}, to{39.0, -97.5, t0 + 3600}, place{38.0, -96.5, 0};
    const auto draw = [&] (const std::optional<Point>& end, const std::optional<Point>& at) {
        QImage image{600, 300, QImage::Format_RGB32};
        image.fill(Qt::green);
        QPainter p{&image};
        MapMeasure::drawOnMap(p, toMap, from, end, at, true, 1.0);
        return image;
    };
    const auto green = QColor{Qt::green}.rgb(), yellow = qRgb(255, 214, 0);
    const auto start = draw(std::nullopt, std::nullopt);
    CHECK(start.pixel(50, 100) == yellow);
    CHECK(start.pixel(150, 100) == green);
    const auto line = draw(to, std::nullopt);
    CHECK(line.pixel(150, 100) == yellow);
    CHECK(line.pixel(250, 100) == yellow);
    CHECK(line.pixel(268, 111) != green);    // the words by the end
    CHECK(line.pixel(350, 200) == green);    // no third mark
    CHECK(draw(to, place).pixel(350, 200) == yellow);

    if (failures == 0) {
        std::printf("measure: all ok\n");
    }
    return failures == 0 ? 0 : 1;
}
