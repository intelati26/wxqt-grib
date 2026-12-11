// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#ifndef ODINOUTAGES_H
#define ODINOUTAGES_H

#include <memory>
#include <set>
#include <string>
#include <vector>
#include <QByteArray>
#include <QDateTime>

// The power outages the utilities report to ODIN, the Outage Data Initiative Nationwide of the Department of Energy and Oak Ridge National
// Laboratory (odin.ornl.gov): its public feed, no key, by county, every 5 to 15 minutes. Only the utilities that take part are in it (about 170
// reporting at a time in December 2026, most of them cooperatives and municipal utilities; many large companies are not): a county with no
// outage in it may have one from a utility that does not report. The text work here needs no network (OdinOutages::fetch reads the feed).
namespace OdinOutages {
    struct UtilityShare {
        std::string name;        // "CITY OF HUNTSVILLE - (AL)"
        std::string eiaId;       // the utility's EIA number
        long customers{0};
    };
    struct County {
        std::string fips;        // "01089"
        long customers{0};       // customers out, all the reporting utilities together
        std::vector<UtilityShare> utilities;   // the most first
    };
    struct Utility {
        std::string name;
        std::string eiaId;
        std::string resolution;  // how finely it reports: "COUNTY", "POINT", "ZIP", "POLYGON", "H3" (empty: not said)
        std::string vendor;      // the outage system's vendor, when said ("nisc", "milsoft-state" ...)
        QDateTime received;      // its last report (UTC)
        long customers{0};       // customers out in its last report
        bool error{false};       // its last report could not be taken in whole
        int counties{0};         // counties it has customers out in (from the county feed)
    };
    struct Snapshot {
        QDateTime read;          // when this program read the feed (UTC)
        std::vector<County> counties;      // the most first
        std::vector<Utility> utilities;    // every utility on ODIN's list, reporting or not
        long customers{0};       // the total out
        bool ok{false};
        std::string error;
        int reportingWithin(int minutes) const;   // the utilities whose last report is that recent
        std::set<std::string> reportingIds(int minutes) const;   // their EIA numbers (those that have one)
    };

    // the county view of the public feed (/odi?format=json&view=county): one row a utility and county, summed here to one a county
    bool parseCounties(const QByteArray& json, std::vector<County>& out, std::string& error);
    // the list of the reporting utilities (/odi/status)
    bool parseStatus(const QByteArray& json, std::vector<Utility>& out, std::string& error);
    // the two together: each utility's count of counties, the total
    void combine(Snapshot& s);

    // both read from odin.ornl.gov (blocking; call from a thread). Kept for two minutes: every screen asking in that time shares one read
    std::shared_ptr<const Snapshot> fetch();
    // a state's two letters from the first two digits of a county code ("40" -> "OK"); "" unknown
    std::string stateOf(const std::string& fips);
    constexpr const char * feedPage = "https://odin.ornl.gov";
}

#endif  // ODINOUTAGES_H
