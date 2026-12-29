// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#include <regex>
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
        if (name == "Value") {   // "3 10th percentile": the order, then the words
            const auto space = raw.find(' ');
            return space == std::string::npos ? raw : raw.substr(space + 1);
        }
        if (name == "Years") {
            return std::to_string(std::atoi(raw.c_str())) + " yr";
        }
        // the dimensions of the recipe table (kinds): what is put around the number
        static const std::map<std::string, std::pair<std::string, std::string>> around{
            {"CAPE", {"", " J/kg"}}, {"Ceiling", {"", " ft"}}, {"Visibility", {"", " mi"}}, {"Helicity", {"", " m2/s2"}}, {"Theta", {"", " K"}}, {"Swell", {"Swell ", ""}},
            {"Reflectivity", {"", " dBZ"}}, {"Runs", {"last ", " runs"}}, {"RH below", {"< ", " %"}}, {"Wind over", {"> ", " mph"}},
            {"UH percentile", {"> ", "th pct"}}, {"Updraft", {"> ", " m/s"}}, {"Wind", {"> ", " kt"}}, {"UH below", {"< -", " m2/s2"}}};
        if (name == "Height") {   // "1176": a height contour of the chart, in decameters
            return raw + " dam";
        }
        if (name == "Heights" || name == "Isobars") {   // "510_552": two contours of the chart
            std::string text = raw;
            std::replace(text.begin(), text.end(), '_', '/');
            return text + (name == "Heights" ? " dam" : " mb");
        }
        if (name == "Statistic") {   // what the ensemble makes of the members
            static const std::map<std::string, std::string> words{{"mean", "Mean"}, {"max", "Maximum"}, {"min", "Minimum"}};
            const auto word = words.find(raw);
            return word == words.end() ? raw : word->second;
        }
        if (name == "Layer") {   // "1000_500": the mb layer
            std::string text = raw;
            std::replace(text.begin(), text.end(), '_', '-');
            return text + " mb";
        }
        if (const auto found = around.find(name); found != around.end()) {
            std::string text = std::to_string(std::atof(raw.c_str()));   // ("99.85", "020", "35": as a number without the trailing zeros)
            text.erase(text.find_last_not_of('0') + 1);
            if (!text.empty() && text.back() == '.') {
                text.pop_back();
            }
            return found->second.first + text + found->second.second;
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
        if (raw == "mean" || raw == "max" || raw == "min") {   // (a statistic: the mean, the maximum, the minimum)
            return raw == "mean" ? 1.0 : raw == "max" ? 2.0 : 3.0;
        }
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
        return named >= 2 || (named == 1 && out.size() == 1) ? text : std::string{};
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
// The recipe: charts whose ids differ by numbers that the alias table (made from an older dump of the charts) does not read as a group. One line per family: the id as a regular expression
// whose groups are the numbers, what each number is (the dropdown's name; see shown()), and the group ("" : the id with the numbers as '#'; a name puts ids of different shapes together).
// A chart the table already folds is left to it; add a family here when the picker lists its charts one by one.
struct Recipe {
    const char * pattern;
    const char * group;
    std::vector<const char *> names;
};

const std::vector<Recipe>& recipes() {
    static const std::vector<Recipe> all{
        // the chance of an amount in a number of hours (SPC REFS: the 1, 12 and 24 hour ones are of different shapes)
        {R"(^snow_(\d+)h_acc_(?:overlap\d+h_)?prob_t>(\d+)$)", "spc_snow_chance", {"Hours", "Amount"}},
        {R"(^qpf_(\d+)h_acc_(?:overlap\d+h_)?prob_t>(\d+)$)", "spc_qpf_chance", {"Hours", "Amount"}},
        // SPC REFS: the statistics and chances by hours; the 1 / 4 hour ones and the 12 / 24 hour (overlapping) ones are written in two shapes of one family
        {R"(^qpf_(\d+)h_acc_(?:overlap\d+h_)?pmmean$)", "spc_qpf_pmmean", {"Hours"}},
        {R"(^qpf_(\d+)h_acc_(?:overlap\d+h_)?mean$)", "spc_qpf_mean", {"Hours"}},
        {R"(^qpf_(\d+)h_acc_(?:overlap\d+h_)?max$)", "spc_qpf_max", {"Hours"}},
        {R"(^snow_(\d+)h_acc_(?:overlap\d+h_)?pmmean$)", "spc_snow_pmmean", {"Hours"}},
        {R"(^snow_(\d+)h_acc_(?:overlap\d+h_)?mean$)", "spc_snow_mean", {"Hours"}},
        {R"(^snow_(\d+)h_acc_(?:overlap\d+h_)?max$)", "spc_snow_max", {"Hours"}},
        {R"(^qpf_(\d+)h_acc_nmep_r\d+_t>(\d+(?:p\d+)?)$)", "spc_qpf_nbhd", {"Hours", "Amount"}},
        {R"(^uh25_(\d+)h_max_(?:overlap(?:\d+h)?_)?max$)", "spc_uh_max", {"Hours"}},
        {R"(^uh25_(\d+)h_max_overlap(?:\d+h)?$)", "spc_uh_member", {"Hours"}},
        {R"(^uh25_(\d+)h_max_overlap(?:\d+h)?_pb_t>(\d+(?:\.\d+)?)p$)", "spc_uh_paintball", {"Hours", "UH percentile"}},
        {R"(^uh25_(\d+)h_max_overlap(?:\d+h)?_nmep_r\d+_t>(\d+(?:\.\d+)?)p$)", "spc_uh_nbhd", {"Hours", "UH percentile"}},
        {R"(^uh25min_(\d+)h_min_overlap(?:\d+h)?_nmep_r\d+_t<-(\d+)$)", "spc_uhmin_nbhd", {"Hours", "UH below"}},
        {R"(^wmax_(\d+)h_max_overlap(?:\d+h)?_nmep_r\d+_t(\d+)$)", "spc_updraft_nbhd", {"Hours", "Updraft"}},
        {R"(^s10m_(\d+)h_max_overlap(?:\d+h)?_nmep_r\d+_t(\d+)$)", "spc_wind_nbhd", {"Hours", "Wind"}},
        {R"(^sbcape_prob_t>(\d+)$)", "", {"CAPE"}},
        {R"(^rh2m_s10m_prob_t<(\d+)_t>(\d+)$)", "", {"RH below", "Wind over"}},
        // the blend: chance of precipitation in hours, a percentile of the snow in hours
        {R"(^(\d+)hour_precip_chance$)", "", {"Hours"}},
        {R"(^(\d+)th_percentile_(\d+)hr_snow$)", "", {"Percentile", "Hours"}},
        // the periods of the snow, freezing rain and ice pellet charts
        {R"(^(?:snowdepth_pos|snow_water|frzr|pellets)_p(\d+)$)", "", {"Hours"}},
        // the chance of a limit
        {R"(^(?:ens_)?prob_cape_(\d+)$)", "", {"CAPE"}},
        {R"(^(?:ens_)?prob_ceil_(\d+)ft$)", "", {"Ceiling"}},
        {R"(^prob_vis_(\d+)mi$)", "", {"Visibility"}},
        {R"(^prob_max_hlcy_(\d+)$)", "", {"Helicity"}},
        {R"(^pool_refc_(\d+)_lag(\d+)$)", "", {"Reflectivity", "Runs"}},
        // a level, a layer, an isentropic surface, a swell
        {R"(^z(\d+)_mean$)", "", {"Level"}},
        {R"(^t(\d+)_mean$)", "", {"Level"}},
        {R"(^u(\d+)_mean$)", "", {"Level"}},
        {R"(^v(\d+)_mean$)", "", {"Level"}},
        {R"(^spread_(\d+)_(?:ht|wnd|temp)$)", "", {"Level"}},
        {R"(^(\d+)_wnd_ht$)", "", {"Level"}},
        {R"(^(\d+)_ht_temp_wnd_spc$)", "", {"Level"}},
        {R"(^(\d+)K_pv$)", "", {"Theta"}},
        {R"(^(?:ens_)?(\d+_\d+)_thick$)", "", {"Layer"}},
        {R"(^pct(\d+)_(?:10m_wnd|2m_temp)$)", "", {"Percentile"}},
        {R"(^swell(\d+)_(?:wv_ht|dir_per)$)", "", {"Swell"}},
        // the contours of the spaghetti and paintball charts (a height or an isobar, or the pair of them), by level
        {R"(^200_(\d+)_ht$)", "contour_200_ht", {"Height"}},
        {R"(^500_(\d+_\d+)_ht$)", "contour_500_ht", {"Heights"}},
        {R"(^mslp_(\d+_\d+)_iso$)", "contour_mslp_iso", {"Isobars"}},
        {R"(^spag_500_(\d+_\d+)$)", "spag_500", {"Heights"}},
        {R"(^spag_mslp_(\d+_\d+)$)", "spag_mslp", {"Isobars"}},
        {R"(^all_spag_500_(\d+_\d+)$)", "all_spag_500", {"Heights"}},
        {R"(^all_spag_mslp_(\d+_\d+)$)", "all_spag_mslp", {"Isobars"}},
        // the statistics of one SPC REFS field (mean, maximum, minimum)
        {R"(^sbcape_(mean|max|min)$)", "spc_sbcape_stat", {"Statistic"}},
        {R"(^gust_(mean|max|min)$)", "spc_gust_stat", {"Statistic"}},
        {R"(^rh2m_(mean|max|min)$)", "spc_rh2m_stat", {"Statistic"}},
        {R"(^fosberg_(mean|max|min)$)", "spc_fosberg_stat", {"Statistic"}},
        {R"(^s10m_01h_max_(mean|max|min)$)", "spc_s10m_stat", {"Statistic"}},
        // thickness types by layer, the isentropic levels, the blend's snow by period
        {R"(^(\d+_\d+)_thick_type$)", "", {"Layer"}},
        {R"(^(\d+)K_isen$)", "", {"Theta"}},
        {R"(^snow_p(\d+)$)", "", {"Hours"}},
    };
    return all;
}

// the recipe's reading of an id: the group (the id's numbers as '#', or the recipe's name), the numbers and what they are; found is false when no line fits
bool readRecipe(const std::string& id, std::string& group, std::string& values, std::vector<std::string>& names, bool namedOnly = false) {
    for (const auto& r : recipes()) {
        if (namedOnly && r.group[0] == '\0') {   // (a line with a group name puts charts of different shapes together: it goes before the table's reading)
            continue;
        }
        static std::map<const Recipe *, std::regex> compiled;
        auto it = compiled.find(&r);
        if (it == compiled.end()) {
            it = compiled.emplace(&r, std::regex{r.pattern}).first;
        }
        std::smatch m;
        if (!std::regex_match(id, m, it->second) || m.size() - 1 != r.names.size()) {
            continue;
        }
        values.clear();
        names.clear();
        std::string made;
        size_t from = 0;
        for (size_t i = 1; i < m.size(); i++) {
            auto number = m[i].str();
            if (number.size() > 2 && number.find('p') != std::string::npos && number.find_first_not_of("0123456789p") == std::string::npos) {
                number[number.find('p')] = '.';   // "0p10": 0.10
            }
            values += (values.empty() ? "" : " | ") + number;
            names.push_back(r.names[i - 1]);
            made += id.substr(from, static_cast<size_t>(m.position(i)) - from) + "#";
            from = static_cast<size_t>(m.position(i)) + static_cast<size_t>(m.length(i));
        }
        made += id.substr(from);
        group = r.group[0] != '\0' ? std::string{r.group} + "#" : made;   // (a named group still needs its '#')
        return true;
    }
    return false;
}

// The value of a field: charts of one field that show a different statistic of the ensemble (the mean, the spread, a percentile, the extreme forecast index, a chance) are one product with a Value
// dropdown. Each family lists its charts by id, in the order of the dropdown; a model offers the ones it has (two or more make the fold, one of them a statistic: see statistic()).
struct ValueFamily {
    const char * title;
    std::vector<std::pair<const char *, const char *>> charts;   // id, what it shows
};

const std::vector<ValueFamily>& valueFamilies() {
    static const std::vector<ValueFamily> all{
        {"2 m Temperature", {{"2m_temp", "Mean and spread"}, {"mean_2m_temp", "Mean of the members"}, {"ens_2m_temp", "Mean (REFS file)"}, {"spread_2m_temp", "Spread"}, {"2m_temp_anom", "Mean, departure from normal"}, {"pct10_2m_temp", "10th percentile"},
                             {"pct50_2m_temp", "Median"}, {"pct90_2m_temp", "90th percentile"}, {"pct50_2m_temp_range", "Median with the 10th / 90th percentile"},
                             {"efi_2m_temp", "Extreme forecast index"}, {"prob_2m_temp_freezing", "Chance at or under freezing"}, {"prob_2m_temp_90f", "Chance at or over 90 F"},
                             {"ens_prob_2m_temp_0C", "Chance under 0 C"}}},
        {"10 m Wind", {{"10m_wnd", "Mean and spread"}, {"ens_10m_wind", "Mean"}, {"spread_10m_wnd", "Spread"}, {"pct10_10m_wnd", "10th percentile"}, {"pct50_10m_wnd", "Median"},
                       {"pct90_10m_wnd", "90th percentile"}, {"efi_10m_wnd", "Extreme forecast index"}, {"ens_prob_10m_wind_25kt", "Chance over 25 kt"}}},
        {"Sea Level Pressure", {{"mslp", "Mean and spread"}, {"ens_mslp", "Mean and spread (REFS file)"}, {"spread_mslp", "Spread"}, {"mslp_anom", "Mean, departure from normal"},
                                {"efi_mslp", "Extreme forecast index"}}},
        {"Precipitable Water", {{"mslp_pwat", "Mean"}, {"spread_pwat", "Spread"}, {"pwat_anom", "Mean, departure from normal"}}},
        {"CAPE", {{"cape", "Mean and spread"}, {"ens_cape", "Mean"}, {"spread_cape", "Spread"}, {"prob_cape_250", "Chance over 250 J/kg"}, {"prob_cape_500", "Chance over 500 J/kg"},
                  {"prob_cape_1000", "Chance over 1000 J/kg"}, {"prob_cape_2000", "Chance over 2000 J/kg"}, {"prob_cape_4000", "Chance over 4000 J/kg"},
                  {"ens_prob_cape_500", "Chance over 500 J/kg"}, {"ens_prob_cape_1000", "Chance over 1000 J/kg"}, {"ens_prob_cape_2000", "Chance over 2000 J/kg"}}},
        {"Precipitation since the Start", {{"ens_range_total", "Median with the 10th / 90th percentile"}, {"prob_total_0.01in", "Chance of 0.01 in or more"},
                  {"prob_total_0.1in", "Chance of 0.1 in or more"}, {"prob_total_0.25in", "Chance of 0.25 in or more"}, {"prob_total_0.5in", "Chance of 0.5 in or more"},
                  {"prob_total_1in", "Chance of 1 in or more"}, {"prob_total_2in", "Chance of 2 in or more"}, {"ens_prob_total_0.01in", "Chance of 0.01 in or more"},
                  {"ens_prob_total_0.1in", "Chance of 0.1 in or more"}, {"ens_prob_total_0.25in", "Chance of 0.25 in or more"}, {"ens_prob_total_0.5in", "Chance of 0.5 in or more"},
                  {"ens_prob_total_1in", "Chance of 1 in or more"}, {"ens_prob_total_2in", "Chance of 2 in or more"}}},
        {"Snow since the Start", {{"ens_snow_total_mean", "Mean"}, {"ens_snow_total_sprd", "Spread"}}},
        {"Snow Depth Change, 24 hours", {{"snodpth_chng_mean", "Mean"}, {"snodpth_chng_sprd", "Spread"}}},
    };
    return all;
}

// a chart only an ensemble has: a single run's field and its departure from normal ("mslp", "mslp_anom") are not the "mean" of anything, and stay charts of their own
bool statistic(const std::string& id) {
    return id.find("spread") != std::string::npos || id.find("sprd") != std::string::npos || id.find("prob_") != std::string::npos || id.compare(0, 3, "pct") == 0 || id.compare(0, 4, "ens_") == 0 ||
           id.compare(0, 4, "efi_") == 0;
}

struct View {
    std::string group;
    std::string values;
    std::string family;
    std::string level;
    std::vector<std::string> names;
    std::string title;   // a title of its own for the fold ("": what the labels share)
    bool single{false};
    bool found{false};
};

View viewOf(const std::string& id) {
    View v;
    for (const auto& family : valueFamilies()) {   // (a statistic of a field: the Value dropdown)
        for (size_t i = 0; i < family.charts.size(); i++) {
            if (id == family.charts[i].first) {
                v.group = std::string{"value_"} + family.title + "#";
                v.values = std::to_string(i + 1) + " " + family.charts[i].second;
                v.family = "Value";
                v.names = {"Value"};
                v.title = family.title;
                v.found = true;
                return v;
            }
        }
    }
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
    if (readRecipe(id, v.group, v.values, v.names, true)) {
        v.family = "Value";
        v.found = true;
        return v;
    }
    if (const auto * entry = ChartAlias::find(id)) {
        const auto table = nameDimensions(entry->group, entry->family);
        const bool reads = std::string{entry->group}.find('#') != std::string::npos && !table.names.empty() &&
                           std::none_of(table.names.begin(), table.names.end(), [] (const std::string& n) { return n.empty(); });
        if (!reads && readRecipe(id, v.group, v.values, v.names)) {   // the table does not read this one as a group: the recipe does
            v.family = "Value";
            v.found = true;
            return v;
        }
        v.group = entry->group;
        v.values = entry->values;
        v.family = entry->family;
        v.level = entry->level;
        v.single = entry->single;
        v.found = true;
        return v;
    }
    if (readRecipe(id, v.group, v.values, v.names)) {   // (a chart the table has no row for)
        v.family = "Value";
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
        if (members.size() < 2) {
            continue;
        }
        const auto first = viewOf(ids[members.front()]);
        if (first.names == std::vector<std::string>{"Value"} && std::none_of(members.begin(), members.end(), [&ids] (size_t m) { return statistic(ids[m]); })) {
            continue;
        }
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
        folded.title = first.title.empty() ? commonLabel(memberLabels) : first.title;
        if (folded.title.empty()) {
            folded.title = first.family;
        }
        out.push_back(std::move(folded));
    }
    return out;
}

}  // namespace ChartControls
