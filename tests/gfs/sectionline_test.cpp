// The cross section's line on the map (MrmsSection::drawOnMap): "A" alone until the other end is picked, then the line and "B". No network.
#include <cstdio>
#include <QApplication>
#include <QImage>
#include <QPainter>
#include "mrms/MrmsSection.h"

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); failures++; } } while (0)

int main(int argc, char ** argv) {
    QApplication app{argc, argv};
    // one degree is 100 pixels
    const auto place = [] (double lat, double lon) { return QPointF{(lon + 100.0) * 100.0, (40.0 - lat) * 100.0}; };
    const MrmsSection::Point a{39.0, -99.5}, b{39.0, -97.5};
    const auto draw = [&] (const std::optional<MrmsSection::Point>& to) {
        QImage image{300, 200, QImage::Format_RGB32};
        image.fill(Qt::green);
        QPainter p{&image};
        MrmsSection::drawOnMap(p, place, a, to, 1.0);
        return image;
    };
    const auto green = QColor{Qt::green}.rgb();
    const auto start = draw(std::nullopt);
    CHECK(start.pixel(50, 92) != green);     // the mark at A
    CHECK(start.pixel(150, 100) == green);   // no line yet
    CHECK(start.pixel(250, 92) == green);    // and no B
    const auto both = draw(b);
    CHECK(both.pixel(50, 92) != green);
    CHECK(both.pixel(150, 100) == qRgb(30, 20, 40));   // the line
    CHECK(both.pixel(150, 102) == qRgb(255, 255, 255));   // with its light edge, to be seen on dark and light
    CHECK(both.pixel(250, 92) != green);     // B
    CHECK(both.pixel(150, 150) == green);
    std::printf(failures ? "%d FAILED\n" : "all ok\n", failures);
    return failures ? 1 : 0;
}
