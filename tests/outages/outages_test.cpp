// The ODIN outage feed readers (src/outages/OdinOutages.cpp) on saved answers of the shape the public feed gives: a county's rows summed, a
// utility's two rows in a county joined, rows with no customers or no county code left out, the utilities' list and the counts that tie them.

#include <cstdio>
#include <string>
#include <QFile>
#include <QTimeZone>
#include "outages/OdinOutages.h"

namespace {
    int failures = 0;
    void check(bool ok, const std::string& what) {
        std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what.c_str());
        if (!ok) {
            failures++;
        }
    }
    QByteArray readFile(const std::string& path) {
        QFile f{QString::fromStdString(path)};
        return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray{};
    }
}

int main(int argc, char ** argv) {
    const std::string dir = argc > 1 ? argv[1] : "fixtures";
    using namespace OdinOutages;
    Snapshot s;
    std::string error;
    check(parseCounties(readFile(dir + "/counties.json"), s.counties, error), "the county feed is read");
    check(s.counties.size() == 3, "three counties with customers out (the zero row and the bad code left out): " + std::to_string(s.counties.size()));
    if (s.counties.size() == 3) {
        check(s.counties[0].fips == "06037" && s.counties[0].customers == 13427, "the most first: 06037 13427");
        const auto& ok = s.counties[2];
        check(ok.fips == "40027" && ok.customers == 1210, "40027 sums its rows: 1180 + 24 + 6 = " + std::to_string(ok.customers));
        check(ok.utilities.size() == 2, "40027 has two utilities (PSO's two rows joined)");
        check(ok.utilities.size() == 2 && ok.utilities[1].customers == 30 && ok.utilities[1].eiaId == "15474", "PSO's share 30, EIA 15474");
        check(ok.utilities.size() == 2 && ok.utilities[0].name == "OKLAHOMA GAS & ELECTRIC", "the bigger share first");
    }
    check(parseStatus(readFile(dir + "/status.json"), s.utilities, error), "the utilities' list is read");
    check(s.utilities.size() == 3, "three utilities");
    if (s.utilities.size() == 3) {
        check(s.utilities[0].name == "CENTERPOINT ENERGY" && s.utilities[0].customers == 4332, "the most out first");
        check(s.utilities[0].received == QDateTime{QDate{2026, 12, 11}, QTime{16, 20, 45, 325}, QTimeZone::utc()}, "its report time, UTC with milliseconds");
        check(s.utilities[2].error && s.utilities[2].resolution.empty() && s.utilities[2].vendor == "nisc", "an error flag, no resolution, the vendor");
    }
    combine(s);
    check(s.customers == 13427 + 4332 + 1210, "the total out: " + std::to_string(s.customers));
    int psoCounties = -1;
    for (const auto& u : s.utilities) {
        if (u.eiaId == "15474") {
            psoCounties = u.counties;
        }
    }
    check(psoCounties == 1, "PSO is out in one county");
    s.read = QDateTime{QDate{2026, 12, 11}, QTime{16, 25}, QTimeZone::utc()};
    check(s.reportingWithin(60) == 2, "two reported within the hour");
    check(stateOf("40027") == "OK" && stateOf("72001") == "PR" && stateOf("99") .empty(), "states from county codes");
    std::vector<County> none;
    check(!parseCounties("<html>busy</html>", none, error) && !error.empty(), "a page that is not the feed is an error, said");
    if (failures == 0) {
        std::printf("all outage feed tests passed\n");
    }
    return failures == 0 ? 0 : 1;
}
