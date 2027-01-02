// A field made by a registered loader (the CFS30's mean) names the runs it came from; the kept copy must name them too, or a chart drawn again says something else than the first time. No network.
#include <cstdio>
#include <map>
#include <string>
#include <QApplication>
#include <QSettings>
#include <QTemporaryDir>
#include "gfs/GfsData.h"
#include "util/MyApplication.h"

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); failures++; } } while (0)

int main(int argc, char ** argv) {
    QApplication app{argc, argv};
    QTemporaryDir folder;
    MyApplication::preferences = new QSettings{folder.filePath("prefs.ini"), QSettings::IniFormat};
    int made = 0;
    GfsData::setLoader("TESTKEPT", [&made] (const GfsData::Run&, int, const GfsData::Want&, GfsGrid::Grid& out, std::string&) {
        made++;
        out.columns = 2;
        out.rows = 2;
        out.step = 1.0;
        out.values = {1.0f, 2.0f, 3.0f, 4.0f};
        out.run = "4 runs, 12-31 06z to 01-01 00z";
        return true;
    });
    GfsData::Source source;
    source.id = "TESTKEPT";
    source.custom = true;
    source.fileUrl = [] (const GfsData::Run&, int, const std::string&) { return std::string{}; };
    source.wholeFile = true;
    GfsData::Config config;
    config.cacheFolder = folder.filePath("cache");
    config.bytes = [] (const std::string&, long long, long long) { return QByteArray{}; };
    GfsData::Want want;
    want.key = "precip";
    want.variable = "precip";
    for (int draw = 0; draw < 2; draw++) {
        std::map<std::string, GfsGrid::Grid> got;
        std::string error;
        CHECK((GfsData{config, source}.load({"20270101", "18"}, 168, {want}, got, error)));
        CHECK(got.size() == 1 && got.begin()->second.run == "4 runs, 12-31 06z to 01-01 00z");
        CHECK(got.size() == 1 && got.begin()->second.values.size() == 4);
    }
    CHECK(made == 1);   // the second draw was the kept copy
    std::printf(failures ? "%d FAILED\n" : "all ok\n", failures);
    return failures ? 1 : 0;
}
