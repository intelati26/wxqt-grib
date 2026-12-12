// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

// The charts of a model that is read like the GFS (its files hold the same fields): the GFS charts it has, each cloned for that model with its own records, and the extras.
#include "gfs/GfsChartInternal.h"
#include <QTimeZone>
#include "gfs/GfsModels.h"

namespace GfsChart {
namespace detail {

GfsGrid::Grid relativeHumidity(const GfsGrid::Grid& temperature, const GfsGrid::Grid& specific, double hPa) {
    auto out = temperature;
    for (size_t i = 0; i < out.values.size(); i++) {
        const double t = temperature.values[i], q = specific.values[i];
        const double e = q * hPa / (0.622 + 0.378 * q);                       // the vapor pressure, hPa
        const double es = 6.112 * std::exp(17.67 * t / (t + 243.5));            // the saturation vapor pressure over water
        out.values[i] = static_cast<float>(std::clamp(100.0 * e / es, 0.0, 100.0));
    }
    return out;
}

void cloneFrom(std::vector<Product>& p, const GfsModels::Def& def, const std::map<std::string, Product>& plainPrecip) {
// ---- AIGFS: the same charts as the GFS, from its two files. Humidity comes as specific humidity (relative humidity is worked out from it with the temperature), and
// precipitation as 6 hour amounts (a period is the amounts of its 6 hour pieces added up).
const auto adapt = [] (const Product& gfs, const char * model, bool specific, bool pieces = true) {
    Product x = gfs;
    x.source = model;
    if (x.source == "CFS" || x.source == "CFS-ANL") {   // the CFS charts' anomalies are from its own normal (cfsNormal)
        const std::string was = "from the 1991-2020 mean";
        if (const auto at = x.fillTitle.find(was); at != std::string::npos) {
            x.fillTitle.replace(at, was.size(), "from the CFS normal (1999-2010)");
        }
    }
    const std::string modelId = model;
    x.needsOfModel = nullptr;   // (the wrapper below asks the GFS chart's own for this model's hours)
    x.needs = [gfs, specific, pieces, modelId] (int hour) {
        std::vector<GfsData::Need> out;
        int end = -1, start = 0;
        for (auto need : gfs.needs || !gfs.needsOfModel ? GfsChart::needs(gfs, hour) : gfs.needsOfModel(modelId, hour)) {
            if (pieces && need.want.variable == "APCP") {   // the running total is not in the file: its pieces are taken below
                (need.want.key == "a0" ? start : end) = need.hour;
                continue;
            }
            if (specific && need.want.variable == "RH" && need.want.level.ends_with(" mb")) {     // the temperature and the specific humidity of that pressure level, the level kept in the keys
                const auto key = need.want.key + "|" + need.want.level;
                auto t = need, q = need;
                t.want.variable = "TMP";
                t.want.key = key + "|t";
                q.want.variable = "SPFH";
                q.want.key = key + "|q";
                out.push_back(t);
                out.push_back(q);
                continue;
            }
            out.push_back(std::move(need));
        }
        if (pieces && end > 0) {
            int n = 0;
            for (int e = end; e > start && e > 0; e -= 6) {
                out.push_back({e, {"w" + std::to_string(n++), "APCP", "surface", std::to_string(e - 6) + "-" + std::to_string(e) + " hour acc fcst", ""}});
            }
        }
        return out;
    };
    x.fallbackNeeds = nullptr;
    x.derive = [gfs] (Grids& g, const Context& context) {
        // relative humidity from each level's pair
        std::vector<std::string> keys;
        for (const auto& [key, grid] : g) {
            const auto bar = key.find('|');
            if (bar != std::string::npos && key.size() > 2 && key.compare(key.size() - 2, 2, "|q") == 0) {
                keys.push_back(key.substr(0, key.size() - 2));
            }
        }
        for (const auto& key : keys) {
            const auto bar = key.find('|');
            const double hPa = std::atof(key.c_str() + bar + 1);   // "rh|500 mb" -> 500
            g[key.substr(0, bar)] = relativeHumidity(g[key + "|t"], g[key + "|q"], hPa);
        }
        // the precipitation of the period: its 6 hour pieces added up, as the running total less nothing (the pieces start where the period does)
        if (g.count("w0")) {
            auto sum = g["w0"];
            for (int i = 1; g.count("w" + std::to_string(i)); i++) {
                const auto& piece = g["w" + std::to_string(i)];
                for (size_t k = 0; k < sum.values.size(); k++) {
                    sum.values[k] += piece.values[k];
                }
            }
            g["a1"] = std::move(sum);
        }
        if (gfs.derive) {
            gfs.derive(g, context);
        }
    };
    if (pieces && gfs.fillTitleFor) {   // the pieces are 6 hours: the period is told from them
        x.fillTitleFor = [x, gfs] (int hour) {
            int lowest = hour;
            for (const auto& need : x.needs(hour)) {
                if (need.want.variable == "APCP") {
                    lowest = std::min(lowest, need.hour - 6);
                }
            }
            const auto original = gfs.fillTitleFor(hour);
            const auto at = original.find(", hours ");
            return (at == std::string::npos ? original : original.substr(0, at)) + ", hours " + std::to_string(std::max(0, lowest)) + "-" + std::to_string(hour);
        };
    }
    return x;
};
// The clone: a model's charts made from the GFS ones as its registry entry says (GfsModels.cpp): the whole list, or only the charts whose fields the model has.
    const auto& rule = def.clone;
    const auto addChart = [&] (const Product& original) {
        auto x = adapt(original, def.id.c_str(), rule.specificHumidity, rule.pieces);
        if (!rule.rename.empty()) {
            const auto inner = x.needs;
            const auto rename = rule.rename;
            x.needs = [inner, rename] (int hour) {
                auto list = inner(hour);
                for (auto& need : list) {
                    const auto found = rename.find(need.want.variable);
                    if (found != rename.end()) {
                        need.want.variable = found->second;
                    }
                }
                return list;
            };
        }
        x.label = rule.labelPrefix + x.label;
        p.push_back(std::move(x));
    };
    const auto fits = [&] (const Product& chart) {
        if (chart.cloneTo && !chart.cloneTo(def.id)) {
            return false;
        }
        for (const auto& part : rule.skip) {
            if (chart.id.find(part) != std::string::npos) {
                return false;
            }
        }
        for (const auto& need : GfsChart::needs(chart, 24)) {
            const auto& w = need.want;
            const bool pressureLevel = w.level.size() > 3 && w.level.compare(w.level.size() - 3, 3, " mb") == 0 && w.level.find("above ground") == std::string::npos;
            if ((!rule.variables.empty() && !rule.variables.count(w.variable)) || (pressureLevel && !rule.levels.empty() && !rule.levels.count(w.level))) {
                return false;
            }
            if (pressureLevel && !rule.fields.empty() && !rule.fields.count(w.variable + "|" + w.level)) {
                return false;
            }
        }
        return true;
    };
    const auto plainOf = [&] (const Product& chart) -> const Product& {   // the chart before the lines were put on it, when the model's maps have none
        for (const auto& prefix : rule.plain) {
            const auto found = plainPrecip.find(chart.id);
            if (chart.id.compare(0, prefix.size(), prefix) == 0 && found != plainPrecip.end()) {
                return found->second;
            }
        }
        return chart;
    };
    const auto size = p.size();
    if (!rule.ids.empty()) {
        for (const auto& id : rule.ids) {
            for (size_t i = 0; i < size; i++) {
                if (p[i].id == id && p[i].source == "GFS") {
                    const auto chart = plainOf(p[i]);
                    if (fits(chart)) {
                        addChart(chart);
                    }
                    break;
                }
            }
        }
    } else {
        for (size_t i = 0; i < size; i++) {
            if (p[i].source == "GFS") {
                const auto chart = plainOf(p[i]);
                if (fits(chart)) {
                    addChart(chart);
                }
            }
        }
    }

    // The Canadian models' own totals of snow, freezing rain and ice pellets (running totals of the water, from the start of the run: the snow as the water it holds, so the snowfall is made at
    // 10:1 as for the GFS, a centimeter of snow to a millimeter of water). Each model's files name them differently (model files: WEASN, WEAFR, WEAPE).
    if (def.id == "HRDPS" || def.id == "RDPS" || def.id == "GDPS") {
        struct Kind {
            const char * id, * variable, * label, * title;
            bool snow;
        };
        for (const Kind kind : {Kind{"snow_water", "WEASN", "Snowfall at 10:1", "Snowfall at 10:1 (the model's snow water)", true},
                                Kind{"frzr", "WEAFR", "Freezing Rain", "Freezing rain (water)", false},
                                Kind{"pellets", "WEAPE", "Ice Pellets", "Ice pellets (water)", false}}) {
            for (const auto& [suffix, period] : {std::pair{"p06", 6}, {"p12", 12}, {"p24", 24}, {"ptot", 0}}) {
                Product x;
                x.id = std::string{kind.id} + "_" + suffix;
                x.source = def.id;
                x.label = std::string{kind.label} + (period == 0 ? ", Total since the Start" : ", every " + std::to_string(period) + " Hours");
                x.needs = [kind, period] (int hour) {
                    std::vector<GfsData::Need> needs;
                    needs.push_back({hour, {"a1", kind.variable, "surface", ""}});
                    const int from = period == 0 ? 0 : std::max(0, hour - period);
                    if (from > 0) {
                        needs.push_back({from, {"a0", kind.variable, "surface", ""}});
                    }
                    return needs;
                };
                x.derive = [] (Grids& g, const Context&) {
                    auto water = g["a1"];
                    if (g.count("a0")) {
                        water = GfsGrid::difference(water, g["a0"]);
                    }
                    for (auto& v : water.values) {
                        v = std::max(0.0f, v);   // (a missing value stays missing)
                    }
                    g["amount"] = std::move(water);   // mm of water; at 10:1 the same number is centimeters of snow
                };
                x.fill = [] (const Grids& g) { return pick(g, "amount"); };
                if (kind.snow) {
                    x.ramp = snowfall();
                    x.quantity = Quantity::Centimeters;
                } else {
                    x.ramp = mixedPrecipitation();
                    x.quantity = Quantity::Millimeters;
                }
                x.legendStep = 0.0;
                x.periodHours = period;
                const std::string title = kind.title;
                x.fillTitleFor = [title, period] (int hour) {
                    return title + ", hours " + std::to_string(period == 0 ? 0 : std::max(0, hour - period)) + "-" + std::to_string(hour);
                };
                p.push_back(std::move(x));
            }
        }
    }
    // WOOF-NAM (hosted): its files hold the precipitation and the snow's water as buckets, not running totals: the bucket of an hour runs from the last multiple of 12 hours ("36-46 hour acc fcst"), so the
    // total since the start is the 12 hour blocks before added to the bucket of the hour, and a period is the total at its end less the total at its start. Snowfall at 10:1 is the snow water (WEASD, a centimeter
    // of snow to a millimeter of water). Freezing rain and ice pellets are the 3 hour buckets of the precipitation (the files have them at multiples of 3 hours: "45-48 hour acc fcst") where the model's type
    // flag (CFRZR, CICEP at the bucket's end) says so; the period's ends are taken to multiples of 3 hours.
    if (def.id == "WOOF-NAM-HOSTED") {
        struct Kind {
            const char * id, * variable, * flag, * label, * title;
            Ramp (*ramp)();
            Quantity quantity;
        };
        const Kind kinds[] = {{"precip", "APCP", "", "Total Precipitation", "Precipitation", precipitation, Quantity::Millimeters},
                              {"snow_water", "WEASD", "", "Snowfall at 10:1", "Snowfall at 10:1 (the model's snow water)", snowfall, Quantity::Centimeters},
                              {"frzr", "APCP", "CFRZR", "Freezing Rain", "Freezing rain (water)", mixedPrecipitation, Quantity::Millimeters},
                              {"pellets", "APCP", "CICEP", "Ice Pellets", "Ice pellets (water)", mixedPrecipitation, Quantity::Millimeters}};
        // the needs of the total since the start at `hour`: the bucket of the hour and each 12 hour block before it, the keys starting with `prefix`
        const auto totalNeeds = [] (const char * variable, int hour, const std::string& prefix) {
            std::vector<GfsData::Need> needs;
            if (hour <= 0) {
                return needs;
            }
            const int start = (hour - 1) / 12 * 12;
            needs.push_back({hour, {prefix + "0", variable, "surface", std::to_string(start) + "-" + std::to_string(hour) + " hour acc fcst", ""}});
            for (int j = 1; j * 12 <= start; j++) {
                needs.push_back({j * 12, {prefix + std::to_string(j), variable, "surface", std::to_string(j * 12 - 12) + "-" + std::to_string(j * 12) + " hour acc fcst", ""}});
            }
            return needs;
        };
        const auto totalOf = [] (const Grids& g, const std::string& prefix, GfsGrid::Grid& sum) {
            for (int j = 0; g.count(prefix + std::to_string(j)); j++) {
                const auto& piece = g.at(prefix + std::to_string(j));
                if (sum.empty()) {
                    sum = piece;
                    std::fill(sum.values.begin(), sum.values.end(), 0.0f);
                }
                if (piece.values.size() == sum.values.size()) {
                    for (size_t k = 0; k < sum.values.size(); k++) {
                        sum.values[k] += piece.values[k];
                    }
                }
            }
        };
        for (const Kind kind : kinds) {
            const bool flagged = *kind.flag != '\0';
            for (const auto& [suffix, period] : {std::pair{"p03", 3}, {"p06", 6}, {"p12", 12}, {"p24", 24}, {"p48", 48}, {"ptot", 0}}) {
                Product x;
                x.id = std::string{kind.id} + "_" + suffix;
                x.source = def.id;
                x.label = std::string{kind.label} + (period == 0 ? ", Total since the Start" : ", every " + std::to_string(period) + " Hours");
                // the period: its start and end (for the flagged kinds, multiples of 3)
                const auto span = [flagged, period] (int hour) {
                    const int end = flagged ? hour / 3 * 3 : hour;
                    const int from = period == 0 ? 0 : std::max(0, end - period);
                    return std::make_pair(from, end);
                };
                x.needs = [kind, flagged, span, totalNeeds] (int hour) {
                    std::vector<GfsData::Need> needs;
                    const auto [from, end] = span(hour);
                    if (!flagged) {
                        needs = totalNeeds(kind.variable, end, "e");
                        for (auto& need : totalNeeds(kind.variable, from, "s")) {
                            needs.push_back(std::move(need));
                        }
                        return needs;
                    }
                    int i = 0;
                    for (int e = end; e > from; e -= 3, i++) {
                        needs.push_back({e, {"w" + std::to_string(i), kind.variable, "surface", std::to_string(e - 3) + "-" + std::to_string(e) + " hour acc fcst", ""}});
                        needs.push_back({e, {"t" + std::to_string(i), kind.flag, "surface", "", ""}});
                    }
                    return needs;
                };
                x.derive = [flagged, totalOf] (Grids& g, const Context&) {
                    GfsGrid::Grid sum;
                    if (!flagged) {
                        GfsGrid::Grid end, start;
                        totalOf(g, "e", end);
                        totalOf(g, "s", start);
                        if (end.empty()) {
                            return;
                        }
                        sum = start.empty() ? end : GfsGrid::difference(end, start);
                    } else {
                        for (int i = 0; g.count("w" + std::to_string(i)); i++) {
                            const auto& piece = g.at("w" + std::to_string(i));
                            const auto flag = g.find("t" + std::to_string(i));
                            if (sum.empty()) {
                                sum = piece;
                                std::fill(sum.values.begin(), sum.values.end(), 0.0f);
                            }
                            if (flag == g.end() || piece.values.size() != sum.values.size() || flag->second.values.size() != sum.values.size()) {
                                continue;
                            }
                            for (size_t k = 0; k < sum.values.size(); k++) {
                                if (flag->second.values[k] >= 0.5f) {
                                    sum.values[k] += std::max(0.0f, piece.values[k]);
                                }
                            }
                        }
                    }
                    for (auto& v : sum.values) {
                        v = std::max(0.0f, v);
                    }
                    g["amount"] = std::move(sum);
                };
                x.fill = [] (const Grids& g) { return pick(g, "amount"); };
                x.ramp = kind.ramp();
                if (std::string{kind.id} == "precip") {
                    x.palette = "precip";
                }
                x.quantity = kind.quantity;
                x.legendStep = 0.0;
                x.periodHours = period;
                const std::string title = kind.title;
                x.fillTitleFor = [title, span] (int hour) {
                    const auto [from, end] = span(hour);
                    return title + ", hours " + std::to_string(from) + "-" + std::to_string(end);
                };
                p.push_back(std::move(x));
            }
        }
    }
}

}  // namespace detail
}  // namespace GfsChart
