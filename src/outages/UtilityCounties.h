// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#ifndef UTILITYCOUNTIES_H
#define UTILITYCOUNTIES_H

#include <map>
#include <set>
#include <string>
#include <vector>

// Which electric utilities serve each county: the Energy Information Administration's form EIA-861 (its Service Territory table), shipped with
// the program (res/utility_counties.txt, made by resourceCreation/createUtilityCounties.py; a year behind, renewed yearly). With ODIN's list of
// reporting utilities it says, for each county, whether its outages can be seen at all: every utility serving it reports, some do, or none do.
namespace UtilityCounties {
    struct Table {
        std::map<std::string, std::vector<std::string>> utilitiesIn;   // county FIPS -> EIA numbers of the utilities serving it
        std::map<std::string, std::string> names;                      // EIA number -> the utility's name
        std::string note;                                              // the file's first note (the year and the sources)
    };
    bool parse(const std::string& text, Table& out);
    const Table& get();   // the shipped table, read once

    enum class Level { Unknown, None, Some, All };
    struct Coverage {
        Level level{Level::Unknown};
        std::vector<std::string> reporting, silent;   // EIA numbers of the utilities serving the county: those that report to ODIN, those that do not
    };
    // a county's coverage, given the EIA numbers of the utilities reporting to ODIN
    Coverage coverageOf(const Table& table, const std::string& fips, const std::set<std::string>& reporting);
    std::string nameOf(const Table& table, const std::string& eiaId);
}

#endif  // UTILITYCOUNTIES_H
