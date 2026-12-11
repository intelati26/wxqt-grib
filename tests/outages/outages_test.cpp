// The ODIN outage feed readers (src/outages/OdinOutages.cpp) on saved answers of the shape the public feed gives: a county's rows summed, a
// utility's two rows in a county joined, rows with no customers or no county code left out, the utilities' list and the counts that tie them;
// and the shipped table of the counties each utility serves (EIA-861), with the coverage it gives a county.

#include <cstdio>
#include <string>
#include <QFile>
#include <QTimeZone>
#include "outages/OdinOutages.h"
#include "outages/UtilityCounties.h"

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
    check(s.reportingIds(60) == std::set<std::string>{"8901", "15474"}, "the EIA numbers of those reporting within the hour");

    // the counties each utility serves
    UtilityCounties::Table table;
    check(UtilityCounties::parse("# note one\n# note two\n14063\tOklahoma Gas & Electric Co\t40027,40109\n15474\tPublic Service Co of Oklahoma\t40027,40143\nbad line\n", table), "a small table is read");
    check(table.note == "note one", "its first note kept");
    check(table.utilitiesIn["40027"].size() == 2 && table.utilitiesIn["40109"].size() == 1, "two utilities serve 40027, one 40109");
    const std::set<std::string> reporting{"15474"};
    const auto both = UtilityCounties::coverageOf(table, "40027", reporting);
    check(both.level == UtilityCounties::Level::Some && both.reporting.size() == 1 && both.silent.size() == 1, "40027: some report (PSO yes, OG&E no)");
    check(UtilityCounties::coverageOf(table, "40109", reporting).level == UtilityCounties::Level::None, "40109: none report");
    check(UtilityCounties::coverageOf(table, "40143", reporting).level == UtilityCounties::Level::All, "40143: all report");
    check(UtilityCounties::coverageOf(table, "99999", reporting).level == UtilityCounties::Level::Unknown, "a county not in the table: unknown");
    check(UtilityCounties::nameOf(table, "14063") == "Oklahoma Gas & Electric Co" && UtilityCounties::nameOf(table, "1") == "utility 1", "names, and a number not in it");
    if (argc > 2) {   // the shipped file
        QFile shipped{argv[2]};
        UtilityCounties::Table real;
        check(shipped.open(QIODevice::ReadOnly) && UtilityCounties::parse(shipped.readAll().toStdString(), real), "the shipped table is read");
        check(real.names.size() > 2500 && real.utilitiesIn.size() > 3000, "it has " + std::to_string(real.names.size()) + " utilities and " + std::to_string(real.utilitiesIn.size()) + " counties");
        const auto& garvin = real.utilitiesIn["40049"];   // (Garvin County, Oklahoma: Rural Electric Coop, EIA 16446, among others)
        check(garvin.size() >= 2, "Garvin County, OK has " + std::to_string(garvin.size()) + " utilities");
        check(!real.utilitiesIn["09110"].empty() && !real.utilitiesIn["02063"].empty(), "Connecticut's planning regions and Alaska's split census areas are served");
    }
    if (failures == 0) {
        std::printf("all outage feed tests passed\n");
    }
    return failures == 0 ? 0 : 1;
}
