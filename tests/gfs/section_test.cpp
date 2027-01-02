// The MRMS cross section (MrmsSection): the heights, the places along the line, what counts as nothing, and the values read under a line from small made-up files. No network; needs GDAL.
#include <cmath>
#include <cstdio>
#include <QApplication>
#include <QFile>
#include <QProcess>
#include <QSettings>
#include <QTemporaryDir>
#include "models/UtilityGrib.h"
#include "mrms/MrmsSection.h"
#include "util/MyApplication.h"

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); failures++; } } while (0)

int main(int argc, char ** argv) {
    QApplication app{argc, argv};
    QTemporaryDir folder;
    MyApplication::preferences = new QSettings{folder.filePath("prefs.ini"), QSettings::IniFormat};
    CHECK(MrmsSection::levels().size() == 33);
    CHECK(MrmsSection::levels().front() == "00.50" && MrmsSection::levels()[10] == "03.00" && MrmsSection::levels()[11] == "03.50" && MrmsSection::levels().back() == "19.00");
    const MrmsSection::Point a{39.5, -96.5}, b{39.5, -93.5};
    CHECK(std::fabs(MrmsSection::kilometers(a, b) - 257.4) < 1.0);
    const auto path = MrmsSection::path(a, b);
    CHECK(path.size() == 258 && std::fabs(path.front().lon - -96.5) < 1e-9 && std::fabs(path.back().lon - -93.5) < 1e-9);
    CHECK(std::isnan(MrmsSection::clean(0, -999)) && std::isnan(MrmsSection::clean(0, -99)) && MrmsSection::clean(0, -5) == -5.0f);
    CHECK(std::isnan(MrmsSection::clean(1, -1)) && std::isnan(MrmsSection::clean(1, 3)) && MrmsSection::clean(2, -2) == -2.0f);

    // a grid of three one-degree columns: 10 in the west, nothing in the middle, 50 in the east
    QFile text{folder.filePath("grid.asc")};
    CHECK(text.open(QIODevice::WriteOnly));
    text.write("ncols 3\nnrows 2\nxllcorner -96.5\nyllcorner 38.5\ncellsize 1.0\n10 -999 50\n10 -999 50\n");
    text.close();
    const auto tif = folder.filePath("grid.tif");
    CHECK(QProcess::execute(QString::fromStdString(UtilityGrib::gdalBinDir()) + "/gdal_translate", {"-q", "-a_srs", "EPSG:4326", text.fileName(), tif}) == 0);
    CHECK(QProcess::execute("gzip", {tif}) == 0);
    const auto s = MrmsSection::read(a, {39.5, -93.6}, [&tif] (int field, int level) { return field == 0 && level < 2 ? tif + ".gz" : QString{}; });
    const auto& low = s.values[0][0];
    CHECK(low.front() == 10.0f && low.back() == 50.0f && std::isnan(low[low.size() / 2]));
    CHECK(s.values[0][1].front() == 10.0f && std::isnan(s.values[0][2].front()) && std::isnan(s.values[1][0].front()));
    CHECK(s.missing == 97);
    std::printf(failures ? "%d FAILED\n" : "all ok\n", failures);
    return failures ? 1 : 0;
}
