// Which CFSv2 run is the newest that will do: it depends on what is read of it. Posting times as measured: member 01's monthly means some 7 h 40 after a run's time, its 6 hourly files some 11 h 15;
// members 02-04 of the 06, 12 and 18Z runs have no monthly means, so nothing may wait for them. No network: which files are there is said here.
#include <cstdio>
#include <set>
#include <string>
#include <QApplication>
#include <QSettings>
#include <QTemporaryDir>
#include "cfs/UtilityCfs.h"
#include "util/MyApplication.h"

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); failures++; } } while (0)

int main(int argc, char ** argv) {
    QApplication app{argc, argv};
    QTemporaryDir folder;
    MyApplication::preferences = new QSettings{folder.filePath("prefs.ini"), QSettings::IniFormat};
    using UtilityCfs::Reads;
    const auto& t2m = *UtilityCfs::find("t2m");
    const auto& z500 = *UtilityCfs::find("z500");
    const UtilityCfs::Run r18{"20270101", "18"}, r12{"20270101", "12"};

    // the files asked about: member 01's, the monthly mean of the first whole month or the 6 hourly file of the variable
    const auto ends = [] (const std::string& url, const std::string& end) { return url.size() >= end.size() && url.compare(url.size() - end.size(), end.size(), end) == 0; };
    CHECK(ends(UtilityCfs::readyIndex(r18, Reads::monthly, t2m), "cfs.20270101/18/monthly_grib_01/flxf.01.2027010118.202702.avrg.grib.grb2.idx"));
    CHECK(ends(UtilityCfs::readyIndex(r18, Reads::monthly, z500), "cfs.20270101/18/monthly_grib_01/pgbf.01.2027010118.202702.avrg.grib.grb2.idx"));
    CHECK(ends(UtilityCfs::readyIndex(r18, Reads::daily, t2m), "cfs.20270101/18/time_grib_01/tmp2m.01.2027010118.daily.grb2.idx"));
    CHECK(ends(UtilityCfs::readyIndex(r18, Reads::daily, z500), "cfs.20270101/18/time_grib_01/z500.01.2027010118.daily.grb2.idx"));

    // 8 hours after the 18Z run's time: its monthly means are up, its 6 hourly files are not
    std::set<std::string> posted{UtilityCfs::readyIndex(r18, Reads::monthly, t2m), UtilityCfs::readyIndex(r12, Reads::monthly, t2m), UtilityCfs::readyIndex(r12, Reads::daily, t2m)};
    const auto there = [&posted] (const std::string& url) { return posted.count(url) > 0; };
    UtilityCfs::Run run;
    CHECK(UtilityCfs::newestWith(r18, Reads::monthly, t2m, there, run) && run.date == "20270101" && run.cycle == "18");
    CHECK(UtilityCfs::newestWith(r18, Reads::daily, t2m, there, run) && run.date == "20270101" && run.cycle == "12");
    // once the 6 hourly files are up too
    posted.insert(UtilityCfs::readyIndex(r18, Reads::daily, t2m));
    CHECK(UtilityCfs::newestWith(r18, Reads::daily, t2m, there, run) && run.cycle == "18");
    // a day with nothing new: back as far as five cycles, over the day's edge, and no further
    const UtilityCfs::Run later{"20270103", "00"}, edge{"20270101", "18"};
    CHECK(UtilityCfs::newestWith(later, Reads::daily, t2m, there, run) && run.date == edge.date && run.cycle == edge.cycle);
    const UtilityCfs::Run tooLate{"20270103", "06"};
    CHECK(!UtilityCfs::newestWith(tooLate, Reads::daily, t2m, there, run));
    std::printf(failures ? "%d FAILED\n" : "all ok\n", failures);
    return failures ? 1 : 0;
}
