// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

// The chance of an amount of precipitation, for every ensemble: the share of the members whose total (or amount in a period) is at or over it.
#include "gfs/GfsChartInternal.h"
#include "gfs/GfsMembers.h"

namespace GfsChart {
namespace detail {

// ---- the chance of an amount of precipitation, for every ensemble: the share of the members whose total (or amount in a period) is at or over it. The bands are those of the commercial ensemble
// maps: white under 10 %, up to a deep red over 90 %.
const Ramp& exceedRamp() {
    static const Ramp chance{{{0.0, QColor{255, 255, 255}}, {10.0, QColor{93, 74, 168}}, {20.0, QColor{45, 120, 184}}, {30.0, QColor{70, 176, 160}}, {40.0, QColor{154, 212, 160}}, {50.0, QColor{244, 244, 176}},
                              {60.0, QColor{246, 216, 138}}, {70.0, QColor{248, 168, 90}}, {80.0, QColor{240, 105, 60}}, {90.0, QColor{140, 10, 58}}}, true};
    return chance;
}

// The chart for an amount (inches) and a period (hours; 0 the total since the start of the run): each member's total at the hour, less its total `period` hours before, and the share at or over the amount
Product exceedProduct(const CumulativeEnsemble& ensemble, const std::string& id, const std::string& label, double inches, int period) {
    const double mm = inches * 25.4 - 1e-6;
    Product x;
    x.source = ensemble.source;
    x.id = id;
    x.label = label;
    x.needs = [ensemble, period] (int hour) {
        std::vector<GfsData::Need> out;
        if (hour < 3 || (period > 0 && hour < period)) {
            return out;
        }
        for (const auto& name : ensemble.members) {
            out.push_back({hour, GfsData::Want{"q" + name, "APCP", "surface", ensemble.forecast(hour), "", name}});
            if (period > 0 && hour - period > 0) {   // the totals are from the start: the period's amount is the difference of two of them
                out.push_back({hour - period, GfsData::Want{"r" + name, "APCP", "surface", ensemble.forecast(hour - period), "", name}});
            }
        }
        return out;
    };
    x.derive = [ensemble, mm, period] (Grids& g, const Context& context) {
        const bool difference = period > 0 && context.hour - period > 0;   // (the period's amount: the total at the hour less the one at its start)
        auto out = GfsMembers::share(GfsMembers::layers(g, difference ? std::vector<std::string>{"q", "r"} : std::vector<std::string>{"q"}, ensemble.members), [mm, difference] (const std::vector<const float *>& member, size_t i) {
            float v = member[0][i];
            if (difference) {
                v -= member[1][i];
            }
            return std::isfinite(v) ? (v >= mm ? 1 : 0) : -1;
        });
        if (out.values.empty()) {
            throw std::runtime_error{"no member could be read"};
        }
        g["qp"] = std::move(out);
        GfsMembers::drop(g, {"q", "r"}, ensemble.members);
    };
    x.fill = [] (const Grids& g) { return pick(g, "qp"); };
    x.ramp = exceedRamp();
    x.legendStep = 10;
    return x;
}

// the same for the members pooled from several ensembles (ENS-ALL): GfsRender reads each member's total, or its amount in the period, onto one grid ("q" + the member's tag)
Product exceedPooledProduct(const std::string& id, const std::string& label, double inches, int period) {
    const double mm = inches * 25.4 - 1e-6;
    Product x;
    x.source = "ENS-ALL";
    x.id = id;
    x.label = label;
    x.pool = {"APCP", "surface", "q"};
    x.pool.periodHours = period;
    x.derive = [mm] (Grids& g, const Context&) {
        std::vector<std::string> tags;
        for (const auto& member : poolMembers()) {
            tags.push_back(member.tag);
        }
        auto out = GfsMembers::share(GfsMembers::layers(g, {"q"}, tags), [mm] (const std::vector<const float *>& member, size_t i) {
            const float v = member[0][i];
            return std::isfinite(v) ? (v >= mm ? 1 : 0) : -1;
        });
        if (out.values.empty()) {
            throw std::runtime_error{"no member could be read"};
        }
        g["qp"] = std::move(out);
        GfsMembers::drop(g, {"q"}, tags);
    };
    x.fill = [] (const Grids& g) { return pick(g, "qp"); };
    x.ramp = exceedRamp();
    x.legendStep = 10;
    return x;
}

// Only the pieces the range charts share: the members' amounts sorted at each point, the median shaded and the 10th and 90th percentile as numbers.
namespace {
// the members' total (or period amount) of one accumulated field, times `factor`: the median shaded, the 10th and 90th percentile as numbers
Product accumulatedRange(const CumulativeEnsemble& ensemble, const std::string& id, const std::string& label, int period, const char * variable, double factor) {
    auto x = exceedProduct(ensemble, id, label, 0.0, period);   // (the same members, hours and run times: the needs)
    x.needs = [ensemble, period, variable] (int hour) {
        std::vector<GfsData::Need> out;
        if (hour < 3 || (period > 0 && hour < period)) {
            return out;
        }
        for (const auto& name : ensemble.members) {
            out.push_back({hour, GfsData::Want{"q" + name, variable, "surface", ensemble.forecast(hour), "", name}});
            if (period > 0 && hour - period > 0) {
                out.push_back({hour - period, GfsData::Want{"r" + name, variable, "surface", ensemble.forecast(hour - period), "", name}});
            }
        }
        return out;
    };
    x.derive = [ensemble, period, factor] (Grids& g, const Context& context) {
        const bool difference = period > 0 && context.hour - period > 0;
        if (difference) {   // the amount of the period: the total at the hour less the one at its start
            for (const auto& member : ensemble.members) {
                auto q = g.find("q" + member);
                const auto r = g.find("r" + member);
                if (q == g.end() || r == g.end() || q->second.values.size() != r->second.values.size()) {
                    continue;
                }
                for (size_t i = 0; i < q->second.values.size(); i++) {
                    q->second.values[i] = std::max(0.0f, q->second.values[i] - r->second.values[i]);   // (a total can dip a hair under the earlier one)
                }
            }
        }
        GfsGrid::Grid p10;
        const auto members = GfsMembers::one(g, "q", ensemble.members, &p10);
        if (p10.values.empty()) {
            throw std::runtime_error{"no member could be read"};
        }
        auto p50 = p10, p90 = p10;
        GfsMembers::sorted(members, p50.values.size(), [&] (const std::vector<float>& values, size_t i) {
            p10.values[i] = GfsMembers::percentile(values, 10);
            p50.values[i] = GfsMembers::percentile(values, 50);
            p90.values[i] = GfsMembers::percentile(values, 90);
        });
        GfsMembers::drop(g, {"q", "r"}, ensemble.members);
        g["p10"] = std::move(p10);
        g["p50"] = std::move(p50);
        g["p90"] = std::move(p90);
        if (factor != 1.0) {
            for (const char * key : {"p10", "p50", "p90"}) {
                for (auto& v : g[key].values) {
                    v = static_cast<float>(v * factor);
                }
            }
        }
    };
    x.fill = [] (const Grids& g) { return pick(g, "p50"); };
    x.legendStep = 0;
    x.pointValues = {{"p10", QColor{30, 80, 200}, "10th percentile"}, {"p90", QColor{200, 40, 30}, "90th percentile"}};
    return x;
}
}  // namespace

Product precipitationRangeProduct(const CumulativeEnsemble& ensemble, const std::string& id, const std::string& label, int period, const std::string&) {
    auto x = accumulatedRange(ensemble, id, label, period, "APCP", 1.0);
    x.ramp = precipitation();
    x.palette = "precip";
    x.quantity = Quantity::Millimeters;
    x.pointDecimals = 2;
    const std::string count = std::to_string(ensemble.members.size());
    x.fillTitleFor = [period, count] (int hour) {
        return std::string{"Median of the "} + count + " members: precipitation " + (period > 0 ? "in the " + std::to_string(std::min(period, hour)) + " hours ending at hour " + std::to_string(hour) : "since the start of the run") +
               ". Numbers: 10th percentile (blue), 90th percentile (red)";
    };
    return x;
}

Product snowRangeProduct(const CumulativeEnsemble& ensemble, const std::string& id, const std::string& label, int period, const std::string&, double ratio) {
    auto x = accumulatedRange(ensemble, id, label, period, "WEASD", ratio);   // (mm of water times the ratio: cm of snow)
    x.ramp = snowfall();
    x.quantity = Quantity::Centimeters;
    x.pointDecimals = 1;
    const std::string count = std::to_string(ensemble.members.size());
    const std::string at = std::to_string(static_cast<int>(ratio)) + ":1";
    x.fillTitleFor = [period, count, at] (int hour) {
        return std::string{"Median of the "} + count + " members: new snow at " + at + " " + (period > 0 ? "in the " + std::to_string(std::min(period, hour)) + " hours ending at hour " + std::to_string(hour) : "since the start of the run") +
               ". Numbers: 10th percentile (blue), 90th percentile (red)";
    };
    return x;
}

Product gustRangeProduct(const std::string& source, const std::vector<std::string>& members, const std::string& id, const std::string& label, const std::string& name) {
    Product x;
    x.source = source;
    x.id = id;
    x.label = label;
    x.needs = [source] (int hour) {
        return hour < 3 ? std::vector<GfsData::Need>{} : GfsMembers::needs(source, "v", "GUST", "surface", hour, std::to_string(hour) + " hour fcst");
    };
    x.derive = [members] (Grids& g, const Context&) {
        GfsGrid::Grid p10;
        const auto list = GfsMembers::one(g, "v", members, &p10);
        if (p10.values.empty()) {
            throw std::runtime_error{"no member could be read"};
        }
        auto p50 = p10, p90 = p10;
        GfsMembers::sorted(list, p50.values.size(), [&] (const std::vector<float>& values, size_t i) {
            p10.values[i] = GfsMembers::percentile(values, 10) * 1.943844f;   // kt
            p50.values[i] = GfsMembers::percentile(values, 50) * 1.943844f;
            p90.values[i] = GfsMembers::percentile(values, 90) * 1.943844f;
        });
        GfsMembers::drop(g, {"v"}, members);
        g["p10"] = std::move(p10);
        g["p50"] = std::move(p50);
        g["p90"] = std::move(p90);
    };
    x.fill = [] (const Grids& g) { return pick(g, "p50"); };
    x.ramp = lowWind();
    x.quantity = Quantity::Other;
    x.fillTitle = "Median of the " + std::to_string(members.size()) + " " + name + " members: 10 m wind gust (kt). Numbers: 10th percentile (blue), 90th percentile (red)";
    x.legendStep = 10;
    x.pointValues = {{"p10", QColor{30, 80, 200}, "10th percentile gust (kt)"}, {"p90", QColor{200, 40, 30}, "90th percentile gust (kt)"}};
    return x;
}

Product temperatureRangeProduct(const std::string& source, const std::vector<std::string>& members, const std::string& id, const std::string& label, const std::string& name) {
    Product x;
    x.source = source;
    x.id = id;
    x.label = label;
    x.needs = [source] (int hour) {
        return hour < 3 ? std::vector<GfsData::Need>{} : GfsMembers::needs(source, "v", "TMP", "2 m above ground", hour, std::to_string(hour) + " hour fcst");
    };
    x.derive = [members] (Grids& g, const Context&) {
        GfsGrid::Grid p10;
        const auto list = GfsMembers::one(g, "v", members, &p10);
        if (p10.values.empty()) {
            throw std::runtime_error{"no member could be read"};
        }
        auto p50 = p10, p90 = p10;
        GfsMembers::sorted(list, p50.values.size(), [&] (const std::vector<float>& values, size_t i) {
            p10.values[i] = GfsMembers::percentile(values, 10);
            p50.values[i] = GfsMembers::percentile(values, 50);
            p90.values[i] = GfsMembers::percentile(values, 90);
        });
        GfsMembers::drop(g, {"v"}, members);
        g["p10"] = std::move(p10);
        g["p50"] = std::move(p50);
        g["p90"] = std::move(p90);
    };
    x.fill = [] (const Grids& g) { return pick(g, "p50"); };
    x.ramp = temperature();
    x.quantity = Quantity::Temperature;
    x.fillTitle = "Median of the " + std::to_string(members.size()) + " " + name + " members: 2 m temperature. Numbers: 10th percentile (blue), 90th percentile (red)";
    x.legendStep = 5;
    x.pointValues = {{"p10", QColor{30, 80, 200}, "10th percentile 2 m temperature"}, {"p90", QColor{200, 40, 30}, "90th percentile 2 m temperature"}};
    return x;
}

}  // namespace detail
}  // namespace GfsChart
