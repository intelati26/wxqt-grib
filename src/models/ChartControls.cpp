// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#include <cstdio>
#include "models/ChartControls.h"
#include <algorithm>
#include <cstdlib>
#include <set>
#include <sstream>
#include "gfs/ChartAlias.h"

namespace ChartControls {

namespace {
    std::vector<std::string> split(const std::string& text, const std::string& by) {
        std::vector<std::string> out;
        size_t from = 0;
        while (true) {
            const auto at = text.find(by, from);
            if (at == std::string::npos) {
                out.push_back(text.substr(from));
                return out;
            }
            out.push_back(text.substr(from, at - from));
            from = at + by.size();
        }
    }

    bool endsWith(const std::string& s, const std::string& end) {
        return s.size() >= end.size() && s.compare(s.size() - end.size(), end.size(), end) == 0;
    }

    std::string ordinal(int n) {
        const int last = n % 100;
        const char * suffix = (last >= 11 && last <= 13) ? "th" : n % 10 == 1 ? "st" : n % 10 == 2 ? "nd" : n % 10 == 3 ? "rd" : "th";
        return std::to_string(n) + suffix;
    }

    // how a dimension's value is shown
    std::string shown(const std::string& name, const std::string& raw) {
        if (name == "Hours") {
            return std::to_string(std::atoi(raw.c_str())) + " h";
        }
        if (name == "Percentile") {
            return ordinal(std::atoi(raw.c_str()));
        }
        if (name == "Level") {
            return raw + " mb";
        }
        if (name == "Years") {
            return std::to_string(std::atoi(raw.c_str())) + " yr";
        }
        if (name == "Amount") {   // "0.10", "12.0", "0.5": as a number, without the trailing zeros
            std::string text = std::to_string(std::atof(raw.c_str()));
            text.erase(text.find_last_not_of('0') + 1);
            if (!text.empty() && text.back() == '.') {
                text.pop_back();
            }
            return text + " in";
        }
        return raw;
    }

    // a number's size for the order of the values
    double sizeOf(const std::string& raw) {
        return std::atof(raw.c_str());
    }

    // what is the same in the labels of the charts of a group, with "..." where they differ; "" when that does not make a name
    std::string commonLabel(const std::vector<std::string>& labels) {
        std::vector<std::vector<std::string>> words;
        for (const auto& l : labels) {
            std::vector<std::string> w;
            std::istringstream in{l};
            std::string word;
            while (in >> word) {
                w.push_back(word);
            }
            words.push_back(std::move(w));
        }
        if (words.empty()) {
            return {};
        }
        for (const auto& w : words) {
            if (w.size() != words.front().size()) {
                return {};
            }
        }
        std::vector<std::string> out;
        for (size_t i = 0; i < words.front().size(); i++) {
            bool same = true;
            for (const auto& w : words) {
                same = same && w[i] == words.front()[i];
            }
            const std::string word = same ? words.front()[i] : std::string{"..."};
            if (word == "..." && !out.empty() && out.back() == "...") {
                continue;
            }
            out.push_back(word);
        }
        std::string text;
        size_t named = 0;
        for (const auto& w : out) {
            text += (text.empty() ? "" : " ") + (w == "..." ? std::string{"\xe2\x80\xa6"} : w);   // (a number that differs is shown as an ellipsis)
            named += w == "..." ? 0 : 1;
        }
        return named >= 2 ? text : std::string{};
    }
}

Naming nameDimensions(const std::string& pattern, const std::string& family) {
    Naming naming;
    const auto parts = split(pattern, "#");
    const size_t n = parts.size() - 1;   // the numbers
    for (size_t i = 0; i < n; i++) {
        const std::string& before = parts[i];
        const std::string& after = parts[i + 1];
        std::string name;
        if (!after.empty() && after[0] == 'h' && (after.size() == 1 || after[1] == '_')) {
            name = "Hours";
        } else if (after == "p" && i + 1 < n && parts[i + 1] == "p") {   // "#p#": an amount as its whole and its hundredths ("0p05"): this number and the next are one choice
            name = "Amount";
            naming.names.push_back(name);
            naming.names.push_back("+");
            i++;
            continue;
        } else if (after.compare(0, 2, "in") == 0 && (after.size() == 2 || after[2] == '_')) {
            name = "Amount";
        } else if (endsWith(before, "_p") && after.empty() && family.find("percentile") != std::string::npos) {
            name = "Percentile";
        } else if (endsWith(before, "precip_p") || (endsWith(before, "p") && after.empty() && family.find("period") != std::string::npos)) {
            name = "Hours";
        } else if (i == 0 && before.empty() && !after.empty() && after[0] == '_') {
            name = "Level";
        }
        naming.names.push_back(name);
    }
    return naming;
}

std::string Folded::idAt(const std::vector<int>& at) const {
    const auto found = table.find(at);
    return found == table.end() ? std::string{} : found->second;
}

std::vector<int> Folded::atOf(const std::string& id) const {
    for (const auto& [at, each] : table) {
        if (each == id) {
            return at;
        }
    }
    return {};
}

bool Folded::allowed(const std::vector<int>& at, size_t d, int value) const {
    auto probe = at;
    probe[d] = value;
    return table.count(probe) > 0;
}

std::vector<int> Folded::nearest(const std::vector<int>& at, size_t changed, int value) const {
    std::vector<int> best;
    int bestDistance = 1 << 30;
    for (const auto& [key, id] : table) {
        (void) id;
        if (key[changed] != value) {
            continue;
        }
        int distance = 0;
        for (size_t i = 0; i < key.size(); i++) {
            if (i != changed) {
                distance += std::abs(key[i] - at[i]);
            }
        }
        if (distance < bestDistance) {
            bestDistance = distance;
            best = key;
        }
    }
    return best;
}

// What the folding reads of a chart: the alias table's entry, or (for a chart the table has no row for: it is generated from a dump of the charts) a rule for the families that came later,
// each with its numbers in the id. `names` says what the numbers are when the id's shape does.
struct View {
    std::string group;
    std::string values;
    std::string family;
    std::string level;
    std::vector<std::string> names;
    bool single{false};
    bool found{false};
};

View viewOf(const std::string& id) {
    View v;
    {   // "prob_snow_24h_12in": the hours and the amount (before the table: its rows for the first two read them as one)
        int hours = 0, inches = 0;
        char tail = 0;
        if (std::sscanf(id.c_str(), "prob_snow_%dh_%din%c", &hours, &inches, &tail) == 2) {
            v.group = "prob_snow_#h_#in";
            v.values = std::to_string(hours) + " | " + std::to_string(inches);
            v.family = "Chance";
            v.names = {"Hours", "Amount"};
            v.found = true;
            return v;
        }
    }
    if (const auto * entry = ChartAlias::find(id)) {
        v.group = entry->group;
        v.values = entry->values;
        v.family = entry->family;
        v.level = entry->level;
        v.single = entry->single;
        v.found = true;
        return v;
    }
    static const struct {
        const char * prefix;
        const char * suffix;
        const char * dimension;
    } rules[] = {{"pmm_precip_p0", "", "Hours"}, {"ffg_chance_p0", "", "Hours"}, {"ffri_6h_", "yr", "Years"}};
    for (const auto& rule : rules) {
        const std::string prefix = rule.prefix, suffix = rule.suffix;
        if (id.size() > prefix.size() + suffix.size() && id.compare(0, prefix.size(), prefix) == 0 && id.compare(id.size() - suffix.size(), suffix.size(), suffix) == 0) {
            const auto number = id.substr(prefix.size(), id.size() - prefix.size() - suffix.size());
            if (!number.empty() && number.find_first_not_of("0123456789") == std::string::npos) {
                v.group = prefix + "#" + suffix;
                v.values = number;
                v.family = "Value";
                v.names = {rule.dimension};
                v.found = true;
                return v;
            }
        }
    }
    return v;
}

std::vector<Folded> fold(const std::vector<std::string>& ids, const std::vector<std::string>& labels) {
    std::map<std::string, std::vector<size_t>> groups;   // pattern -> the positions of its charts in `ids`
    std::vector<std::string> order;
    for (size_t i = 0; i < ids.size(); i++) {
        const auto entry = viewOf(ids[i]);
        if (!entry.found || entry.group.find('#') == std::string::npos || entry.single) {
            continue;
        }
        const std::string group = entry.group;
        if (!groups.count(group)) {
            order.push_back(group);
        }
        groups[group].push_back(i);
    }
    std::vector<Folded> out;
    for (const auto& pattern : order) {
        const auto& members = groups[pattern];
        if (members.size() < 3) {
            continue;
        }
        const auto first = viewOf(ids[members.front()]);
        Naming naming;
        if (first.names.empty()) {
            naming = nameDimensions(pattern, first.family);
        } else {
            naming.names = first.names;
        }
        if (naming.names.empty() || std::any_of(naming.names.begin(), naming.names.end(), [] (const std::string& s) { return s.empty(); })) {
            continue;
        }
        if (naming.names.front() == "Level" && !endsWith(first.level, "mb") && !first.level.empty()) {   // a level in meters or on a surface is not a pressure level
            continue;
        }
        // each chart's numbers, with the merged ones (an amount's whole and hundredths) put together
        struct Chart {
            std::string id;
            std::vector<std::string> raw;
        };
        std::vector<Chart> charts;
        bool ok = true;
        for (const auto m : members) {
            const auto entry = viewOf(ids[m]);
            const auto numbers = split(entry.values, " | ");
            if (numbers.size() != naming.names.size()) {
                ok = false;
                break;
            }
            Chart chart{ids[m], {}};
            for (size_t d = 0; d < numbers.size(); d++) {
                if (naming.names[d] == "+") {
                    chart.raw.back() += "." + numbers[d];
                } else {
                    chart.raw.push_back(numbers[d]);
                }
            }
            charts.push_back(std::move(chart));
        }
        if (!ok) {
            continue;
        }
        Folded folded;
        folded.pattern = pattern;
        std::vector<std::string> names;
        for (const auto& name : naming.names) {
            if (name != "+") {
                names.push_back(name);
            }
        }
        for (size_t d = 0; d < names.size(); d++) {
            std::set<std::pair<double, std::string>> values;
            for (const auto& chart : charts) {
                values.insert({sizeOf(chart.raw[d]), chart.raw[d]});
            }
            Dimension dim;
            dim.name = names[d];
            for (const auto& [size, raw] : values) {
                (void) size;
                dim.raw.push_back(raw);
                dim.values.push_back(shown(dim.name, raw));
            }
            folded.dimensions.push_back(std::move(dim));
        }
        for (const auto& chart : charts) {
            std::vector<int> at;
            for (size_t d = 0; d < names.size(); d++) {
                const auto& raw = folded.dimensions[d].raw;
                at.push_back(static_cast<int>(std::find(raw.begin(), raw.end(), chart.raw[d]) - raw.begin()));
            }
            folded.table[at] = chart.id;
            folded.ids.push_back(chart.id);
        }
        // a dimension with one value is no choice: the group is folded only if some number does vary
        if (std::all_of(folded.dimensions.begin(), folded.dimensions.end(), [] (const Dimension& d) { return d.values.size() < 2; })) {
            continue;
        }
        std::vector<std::string> memberLabels;
        for (const auto m : members) {
            memberLabels.push_back(m < labels.size() ? labels[m] : std::string{});
        }
        folded.title = commonLabel(memberLabels);
        if (folded.title.empty()) {
            folded.title = first.family;
        }
        out.push_back(std::move(folded));
    }
    return out;
}

}  // namespace ChartControls
