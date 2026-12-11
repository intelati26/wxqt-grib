// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#include "outages/UtilityCounties.h"
#include <mutex>
#include <sstream>
#include <QFile>

bool UtilityCounties::parse(const std::string& text, Table& out) {
    out = Table{};
    std::istringstream in{text};
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (line.empty()) {
            continue;
        }
        if (line[0] == '#') {
            if (out.note.empty()) {
                out.note = line.substr(line.find_first_not_of("# "));
            }
            continue;
        }
        const auto a = line.find('\t');
        const auto b = a == std::string::npos ? a : line.find('\t', a + 1);
        if (b == std::string::npos) {
            continue;
        }
        const auto id = line.substr(0, a);
        out.names[id] = line.substr(a + 1, b - a - 1);
        std::istringstream codes{line.substr(b + 1)};
        std::string fips;
        while (std::getline(codes, fips, ',')) {
            if (fips.size() == 5) {
                out.utilitiesIn[fips].push_back(id);
            }
        }
    }
    return !out.utilitiesIn.empty();
}

const UtilityCounties::Table& UtilityCounties::get() {
    static std::once_flag once;
    static Table table;
    std::call_once(once, [] {
        QFile file{":/res/utility_counties.txt"};
        if (file.open(QIODevice::ReadOnly)) {
            parse(file.readAll().toStdString(), table);
        }
    });
    return table;
}

UtilityCounties::Coverage UtilityCounties::coverageOf(const Table& table, const std::string& fips, const std::set<std::string>& reporting) {
    Coverage c;
    const auto found = table.utilitiesIn.find(fips);
    if (found == table.utilitiesIn.end() || found->second.empty()) {
        return c;
    }
    for (const auto& id : found->second) {
        (reporting.count(id) != 0 ? c.reporting : c.silent).push_back(id);
    }
    c.level = c.reporting.empty() ? Level::None : c.silent.empty() ? Level::All : Level::Some;
    return c;
}

std::string UtilityCounties::nameOf(const Table& table, const std::string& eiaId) {
    const auto found = table.names.find(eiaId);
    return found == table.names.end() ? "utility " + eiaId : found->second;
}
