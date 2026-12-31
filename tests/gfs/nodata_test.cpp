// The GFS family writes 9999 (meters) for the snow depth over water: read as "no data" and not as snow, for the snow depth only (9999 m is a real height). The whole way from a GRIB message made
// here (GDAL writes it) through GfsData, fetched and then from the cache.
#include <cmath>
#include <cstdio>
#include <map>
#include <QDir>
#include <QFile>
#include <QProcess>
#include <QSettings>
#include <QTemporaryDir>
#include "gfs/GfsData.h"
#include "gfs/GfsGrid.h"
#include "gfs/GfsModels.h"
#include "util/MyApplication.h"

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); failures++; } } while (0)

int main() {
    CHECK(GfsGrid::noData("SNOD", 9999.0f));
    CHECK(!GfsGrid::noData("SNOD", 0.0f) && !GfsGrid::noData("SNOD", 12.5f));
    CHECK(!GfsGrid::noData("HGT", 9999.0f));

    QTemporaryDir folder;
    MyApplication::preferences = new QSettings{folder.filePath("prefs.ini"), QSettings::IniFormat};
    {   // 4 x 3 cells: two of water, snow of 0, 0.5 and 2 m
        QFile f{folder.filePath("in.asc")};
        CHECK(f.open(QIODevice::WriteOnly));
        f.write("ncols 4\nnrows 3\nxllcorner -100\nyllcorner 40\ncellsize 1\n9999 9999 0 0.5\n0 0 2 2\n0.5 0.5 0 0\n");
    }
    QProcess::execute("gdal_translate", {"-q", "-of", "GRIB", "-a_srs", "EPSG:4326", "-ot", "Float64", folder.filePath("in.asc"), folder.filePath("in.grb2")});
    QFile grib{folder.filePath("in.grb2")};
    CHECK(grib.open(QIODevice::ReadOnly));
    const QByteArray message = grib.readAll();
    CHECK(message.startsWith("GRIB"));
    const auto * def = GfsModels::find("GFS1");
    CHECK(def != nullptr);
    if (def == nullptr || message.isEmpty()) {
        return 1;
    }
    GfsData::Config config;
    config.gdalBin = "/usr/bin";
    config.cacheFolder = folder.filePath("cache");
    config.bytes = [&message] (const std::string& url, long long, long long) {
        const QByteArray end = QByteArray::number(message.size());
        return url.find(".idx") != std::string::npos ? "1:0:d=2026123100:SNOD:surface:6 hour fcst:\n2:" + end + ":d=2026123100:HGT:300 mb:6 hour fcst:\n" : message;
    };
    const GfsData data{config, def->source("")};
    GfsData::Want snow, height;
    snow.key = "s";
    snow.variable = "SNOD";
    snow.level = "surface";
    height.key = "h";
    height.variable = "HGT";
    height.level = "300 mb";
    for (int pass = 0; pass < 2; pass++) {   // fetched, then from the cache
        std::map<std::string, GfsGrid::Grid> out;
        std::string error;
        CHECK(data.load({"20261231", "00"}, 6, {snow, height}, out, error));
        if (!error.empty()) {
            std::printf("%s\n", error.c_str());
        }
        int empty = 0, sentinel = 0;
        float largest = 0.0f;
        for (const float v : out["s"].values) {
            empty += std::isnan(v);
            largest = std::isnan(v) ? largest : std::max(largest, v);
        }
        for (const float v : out["h"].values) {
            sentinel += v == 9999.0f;
        }
        CHECK(out["s"].values.size() == 12 && empty == 2);
        CHECK(std::abs(largest - 2.0f) < 0.01f);
        CHECK(sentinel == 2);
    }
    std::printf(failures == 0 ? "OK\n" : "FAILED: %d\n", failures);
    return failures == 0 ? 0 : 1;
}
