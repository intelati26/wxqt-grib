// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

// The chance of a field over or under a value, the same for every ensemble ("Build a chart"): the share of the members that pass the user's limit. What a model offers and how its files name
// the fields are in its definition (`chance_fields`, `member_forecast`, `member_precip`: docs/model-files.md, "Ensembles"); the fields themselves, their units and the values offered are here.

#include "gfs/GfsChance.h"
#include <cmath>
#include <stdexcept>
#include "gfs/GfsChartInternal.h"
#include "gfs/GfsMembers.h"
#include "gfs/GfsModels.h"

namespace GfsChart {
namespace detail {

namespace {
    enum class Kind { Instant, Speed, SixHour, Heat, Rain };
    struct Field {
        const char * id;
        const char * title;          // the template's line in "Build a chart"
        const char * label;          // the setting's label ("Wind over")
        const char * unit;
        std::vector<double> choices;
        double standard;
        const char * what;           // "a 10 m wind": the chart's title says "Chance of a 10 m wind over 20 kt"
        bool above;
        Kind kind;
        const char * variable;
        const char * level;
        const char * six;            // Kind::SixHour: "min", "max" or "ave" of the 6 hours ending at the hour
        std::function<float(double)> toFile;   // the user's value in the file's unit
    };
    float fahrenheit(double f) {   // the grids are in degrees C (GDAL turns the GRIB temperatures from K)
        return static_cast<float>((f - 32.0) * 5.0 / 9.0);
    }
    std::function<float(double)> scaled(double factor) {
        return [factor] (double v) { return static_cast<float>(v * factor); };
    }
    const std::vector<double> rainHours{6, 12, 18, 24, 30, 36, 42, 48, 54, 60, 72, 84, 96, 120, 168, 240};

    const std::vector<Field>& fields() {
        static const std::vector<Field> list{
            {"rain_over", "Chance of rain over a limit in a period", "Rain over", "in", {0.01, 0.1, 0.25, 0.5, 1, 1.5, 2, 3, 4, 5, 6, 8, 10}, 1, "rain", true, Kind::Rain, "APCP", "surface", "", scaled(25.4)},
            {"rain_under", "Chance of rain under a limit in a period (dry)", "Rain under", "in", {0.01, 0.1, 0.25, 0.5, 1}, 0.01, "rain", false, Kind::Rain, "APCP", "surface", "", scaled(25.4)},
            {"temp_under", "Chance of a 2 m temperature under a limit", "Temperature under", "F", {-40, -20, 0, 10, 20, 25, 28, 32, 40, 50, 60, 70}, 32, "a 2 m temperature", false, Kind::Instant, "TMP", "2 m above ground", "", fahrenheit},
            {"temp_over", "Chance of a 2 m temperature over a limit", "Temperature over", "F", {70, 80, 90, 95, 100, 105, 110, 115}, 90, "a 2 m temperature", true, Kind::Instant, "TMP", "2 m above ground", "", fahrenheit},
            {"tmin_under", "Chance of a 6 hour minimum temperature under a limit", "Lowest in 6 hours under", "F", {-40, -20, 0, 20, 32, 40}, 32, "a 6 hour minimum temperature", false, Kind::SixHour, "TMIN", "2 m above ground", "min", fahrenheit},
            {"tmax_over", "Chance of a 6 hour maximum temperature over a limit", "Highest in 6 hours over", "F", {70, 80, 90, 100, 110, 120}, 90, "a 6 hour maximum temperature", true, Kind::SixHour, "TMAX", "2 m above ground", "max", fahrenheit},
            {"tmax_under", "Chance of a 6 hour maximum temperature under a limit", "Highest in 6 hours under", "F", {-40, -20, 0, 20, 32}, 20, "a 6 hour maximum temperature", false, Kind::SixHour, "TMAX", "2 m above ground", "max", fahrenheit},
            {"dewpoint_over", "Chance of a dewpoint over a limit", "Dewpoint over", "F", {50, 55, 60, 65, 70, 75, 80}, 65, "a 2 m dewpoint", true, Kind::Instant, "DPT", "2 m above ground", "", fahrenheit},
            {"heat_over", "Chance of a heat index over a limit", "Heat index over", "F", {90, 100, 105, 110, 115, 120}, 105, "a heat index", true, Kind::Heat, "TMP", "2 m above ground", "", fahrenheit},
            {"rh_under", "Chance of a relative humidity under a limit", "Humidity under", "%", {5, 10, 15, 20, 30}, 15, "a 2 m relative humidity", false, Kind::Instant, "RH", "2 m above ground", "", scaled(1.0)},
            {"wind_over", "Chance of a 10 m wind over a limit", "Wind over", "kt", {10, 15, 20, 30, 40, 50, 75}, 20, "a 10 m wind", true, Kind::Speed, "UGRD", "10 m above ground", "", scaled(0.514444)},
            {"gust_over", "Chance of wind gusts over a limit", "Gusts over", "kt", {20, 25, 30, 35, 40, 50, 60, 70}, 35, "wind gusts", true, Kind::Instant, "GUST", "surface", "", scaled(0.514444)},
            {"mslp_under", "Chance of a sea level pressure under a limit", "Pressure under", "mb", {960, 965, 970, 980, 990, 1000}, 990, "a sea level pressure", false, Kind::Instant, "PRMSL", "mean sea level", "", scaled(100.0)},
            {"mslp_over", "Chance of a sea level pressure over a limit", "Pressure over", "mb", {1020, 1030, 1035, 1040}, 1030, "a sea level pressure", true, Kind::Instant, "PRMSL", "mean sea level", "", scaled(100.0)},
            {"pw_over", "Chance of precipitable water over a limit", "Precipitable water over", "in", {1, 1.25, 1.5, 1.75, 2, 2.25}, 1.5, "precipitable water", true, Kind::Instant, "PWAT", "entire atmosphere (considered as a single layer)", "", scaled(25.4)},
            {"cloud_under", "Chance of a 6 hour mean cloud cover under a limit", "Cloud cover under", "%", {10, 30}, 10, "a 6 hour mean cloud cover", false, Kind::SixHour, "TCDC", "entire atmosphere", "ave", scaled(1.0)},
            {"cloud_over", "Chance of a 6 hour mean cloud cover over a limit", "Cloud cover over", "%", {70, 90}, 90, "a 6 hour mean cloud cover", true, Kind::SixHour, "TCDC", "entire atmosphere", "ave", scaled(1.0)},
            {"cape_over", "Chance of CAPE over a limit", "CAPE over", "J/kg", {250, 500, 1000, 1500, 2000, 3000, 4000, 5000, 6000, 8000}, 1000, "surface-based CAPE", true, Kind::Instant, "CAPE", "surface", "", scaled(1.0)},
            {"mucape_over", "Chance of the most unstable CAPE over a limit", "MUCAPE over", "J/kg", {250, 500, 1000, 1500, 2000, 3000, 4000}, 500, "most unstable CAPE", true, Kind::Instant, "CAPE", "255-0 mb above ground", "", scaled(1.0)},
            {"z500_over", "Chance of a 500 mb height over a limit", "500 mb height over", "m", {5760, 5820, 5880, 5940, 6000}, 5940, "a 500 mb height", true, Kind::Instant, "HGT", "500 mb", "", scaled(1.0)},
        };
        return list;
    }

    const Field * fieldOf(const std::string& id) {
        for (const auto& f : fields()) {
            if (id == f.id) {
                return &f;
            }
        }
        return nullptr;
    }

    std::string replaced(std::string text, const std::string& mark, const std::string& with) {
        for (auto at = text.find(mark); at != std::string::npos; at = text.find(mark, at + with.size())) {
            text.replace(at, mark.size(), with);
        }
        return text;
    }

    // how the model's files name a field of one time: `member_forecast` ("{hour} hour fcst"; "any": a file of its own, whatever it says)
    std::string instantForecast(const GfsModels::Def::Ensemble& e, int hour) {
        return e.forecast == "any" ? std::string{} : replaced(e.forecast, "{hour}", std::to_string(hour));
    }

    // `member_precip`: "pieces 6" (each file the amount of the 6 hours to it) or "total <forecast>" (each file the total since the start: "0-{hour} hour acc fcst", "0-*")
    struct Precip {
        int pieces{0};
        std::string total;
    };
    Precip precipOf(const GfsModels::Def::Ensemble& e) {
        Precip p;
        if (e.precip.compare(0, 7, "pieces ") == 0) {
            p.pieces = std::max(1, std::atoi(e.precip.c_str() + 7));
        } else if (e.precip.compare(0, 6, "total ") == 0) {
            p.total = e.precip.substr(6);
        }
        return p;
    }

    // the share of the members that pass, as the GEFS charts have always worked it out: "v" + key of each member; the members' grids dropped
    void shareOf(Grids& g, const std::vector<std::string>& keys, const std::vector<std::string>& prefixes, const std::function<int(const std::vector<const float *>&, size_t)>& test) {
        auto result = GfsMembers::share(GfsMembers::layers(g, prefixes, keys), test);
        if (result.values.empty()) {
            throw std::runtime_error{"no member could be read"};
        }
        g["share"] = std::move(result);
        GfsMembers::drop(g, prefixes, keys);
    }

    Product chanceChart(const std::string& model, const Field& field, const std::vector<double>& v) {
        const auto * def = GfsModels::find(model);
        if (def == nullptr) {
            throw std::runtime_error{"no model " + model};
        }
        const auto ensemble = def->ensemble;
        const auto keys = GfsMembers::keys(model);
        const std::string count = std::to_string(keys.size());
        Product x;
        x.source = model;
        x.ramp = probability();
        x.palette = "prob";
        x.legendStep = 10;
        x.fill = [] (const Grids& g) { return pick(g, "share"); };
        if (field.kind == Kind::Rain) {   // the amount in a period ending at the hour (the members' own pieces summed, or the difference of two running totals)
            const double inches = v.at(0);
            const int window = std::max(6, static_cast<int>(std::lround(v.at(1) / 6.0)) * 6);
            const bool over = field.above;
            const auto precip = precipOf(ensemble);
            x.id = generatedId(field.id, {inches, static_cast<double>(window)});
            x.label = std::string{"Chance of "} + (over ? "more" : "less") + " than " + trimmed(inches) + " in of rain in " + std::to_string(window) + " hours";
            if (precip.pieces > 0) {
                const int piece = precip.pieces;
                x.needs = [model, piece, window] (int hour) {
                    std::vector<GfsData::Need> out;
                    if (hour < piece || hour % piece != 0) {   // the members' precipitation is in pieces
                        return out;
                    }
                    for (int end = hour, k = 0; end >= piece && end > hour - window; end -= piece, k++) {
                        for (auto& need : GfsMembers::needs(model, "a" + std::to_string(k) + "_", "APCP", "surface", end, std::to_string(end - piece) + "-" + std::to_string(end) + " hour acc fcst")) {
                            out.push_back(std::move(need));
                        }
                    }
                    return out;
                };
                x.derive = [keys, piece, inches, window, over] (Grids& g, const Context& context) {
                    const int pieces = std::min(window, context.hour) / piece;
                    for (const auto& name : keys) {   // each member's total over the period
                        auto total = g.at("a0_" + name);
                        for (int k = 1; k < pieces; k++) {
                            const auto& more = g.at("a" + std::to_string(k) + "_" + name);
                            for (size_t i = 0; i < total.values.size(); i++) {
                                total.values[i] += more.values[i];
                            }
                        }
                        g["t" + name] = std::move(total);
                    }
                    for (auto it = g.begin(); it != g.end();) {   // the pieces are not needed again: the members' pieces are a lot to carry
                        it = it->first.size() > 1 && it->first[0] == 'a' && std::isdigit(static_cast<unsigned char>(it->first[1])) ? g.erase(it) : std::next(it);
                    }
                    const double mm = inches * 25.4;
                    shareOf(g, keys, {"t"}, [mm, over] (const std::vector<const float *>& member, size_t i) {
                        const float a = member[0][i];
                        return std::isnan(a) ? -1 : (over ? a > mm : a < mm) ? 1 : 0;
                    });
                };
            } else {
                const std::string total = precip.total;
                x.needs = [model, total, window] (int hour) {
                    std::vector<GfsData::Need> out;
                    if (hour < 1) {
                        return out;
                    }
                    out = GfsMembers::needs(model, "q", "APCP", "surface", hour, replaced(total, "{hour}", std::to_string(hour)));
                    if (hour - window > 0) {   // the period's amount: the total at the hour less the one at its start
                        for (auto& need : GfsMembers::needs(model, "r", "APCP", "surface", hour - window, replaced(total, "{hour}", std::to_string(hour - window)))) {
                            out.push_back(std::move(need));
                        }
                    }
                    return out;
                };
                x.derive = [keys, inches, window, over] (Grids& g, const Context& context) {
                    const bool difference = context.hour - window > 0;
                    const double mm = inches * 25.4;
                    shareOf(g, keys, difference ? std::vector<std::string>{"q", "r"} : std::vector<std::string>{"q"}, [mm, over, difference] (const std::vector<const float *>& member, size_t i) {
                        float a = member[0][i];
                        if (difference) {
                            a -= member[1][i];
                        }
                        return std::isnan(a) ? -1 : (over ? a > mm : a < mm) ? 1 : 0;
                    });
                    GfsMembers::drop(g, {"q", "r"}, keys);
                };
            }
            x.fillTitleFor = [inches, window, over, count] (int hour) {
                const int used = std::min(window, hour);
                return std::string{"Chance of "} + (over ? "more" : "less") + " than " + trimmed(inches) + " in of precipitation in the " + std::to_string(used) + " hours ending at hour " + std::to_string(hour) + " (% of the " + count + " members)";
            };
            return x;
        }
        const double value = v.at(0);
        x.id = generatedId(field.id, {value});
        const std::string words = std::string{"Chance of "} + field.what + (field.above ? " over " : " under ") + trimmed(value) + " " + field.unit;
        x.label = words;
        x.fillTitle = words + " (% of the " + count + " members)";
        const std::string variable = field.variable, level = field.level, six = field.six;
        switch (field.kind) {
            case Kind::Instant:
                x.needs = [model, ensemble, variable, level] (int hour) { return hour < 1 ? std::vector<GfsData::Need>{} : GfsMembers::needs(model, "v", variable, level, hour, instantForecast(ensemble, hour)); };
                break;
            case Kind::Speed:
                x.needs = [model, ensemble] (int hour) {
                    if (hour < 1) {
                        return std::vector<GfsData::Need>{};
                    }
                    auto out = GfsMembers::needs(model, "u", "UGRD", "10 m above ground", hour, instantForecast(ensemble, hour));
                    for (auto& need : GfsMembers::needs(model, "w", "VGRD", "10 m above ground", hour, instantForecast(ensemble, hour))) {
                        out.push_back(std::move(need));
                    }
                    return out;
                };
                break;
            case Kind::Heat:
                x.needs = [model, ensemble] (int hour) {
                    if (hour < 1) {
                        return std::vector<GfsData::Need>{};
                    }
                    auto out = GfsMembers::needs(model, "t", "TMP", "2 m above ground", hour, instantForecast(ensemble, hour));
                    for (auto& need : GfsMembers::needs(model, "h", "RH", "2 m above ground", hour, instantForecast(ensemble, hour))) {
                        out.push_back(std::move(need));
                    }
                    return out;
                };
                break;
            case Kind::SixHour:   // the 6 hours ending at the hour: their largest, smallest or average
                x.needs = [model, variable, level, six] (int hour) {
                    return hour < 6 || hour % 6 != 0 ? std::vector<GfsData::Need>{} : GfsMembers::needs(model, "v", variable, level, hour, std::to_string(hour - 6) + "-" + std::to_string(hour) + " hour " + six + " fcst");
                };
                break;
            case Kind::Rain:
                break;
        }
        const Kind kind = field.kind;
        const float edge = field.toFile(value);
        const bool above = field.above;
        x.derive = [keys, kind, edge, above] (Grids& g, const Context&) {
            if (kind == Kind::Speed) {   // 10 m wind speed (m/s) from the components
                for (const auto& name : keys) {
                    auto u = std::move(g.at("u" + name));
                    const auto& w = g.at("w" + name);
                    for (size_t i = 0; i < u.values.size(); i++) {
                        u.values[i] = std::hypot(u.values[i], w.values[i]);
                    }
                    g["v" + name] = std::move(u);
                    g.erase("u" + name);
                    g.erase("w" + name);
                }
            } else if (kind == Kind::Heat) {   // the heat index (K) from the 2 m temperature and humidity: the National Weather Service's regression, with its adjustments
                for (const auto& name : keys) {
                    auto t = std::move(g.at("t" + name));
                    const auto& rh = g.at("h" + name);
                    for (size_t i = 0; i < t.values.size(); i++) {
                        const double f = t.values[i] * 9.0 / 5.0 + 32.0, r = rh.values[i];
                        double hi = f;
                        if (f >= 80.0) {
                            hi = -42.379 + 2.04901523 * f + 10.14333127 * r - 0.22475541 * f * r - 0.00683783 * f * f - 0.05481717 * r * r + 0.00122874 * f * f * r + 0.00085282 * f * r * r - 0.00000199 * f * f * r * r;
                            if (r < 13.0 && f <= 112.0) {
                                hi -= (13.0 - r) / 4.0 * std::sqrt((17.0 - std::abs(f - 95.0)) / 17.0);
                            } else if (r > 85.0 && f <= 87.0) {
                                hi += (r - 85.0) / 10.0 * (87.0 - f) / 5.0;
                            }
                        }
                        t.values[i] = static_cast<float>((hi - 32.0) * 5.0 / 9.0);
                    }
                    g["v" + name] = std::move(t);
                    g.erase("t" + name);
                    g.erase("h" + name);
                }
            }
            shareOf(g, keys, {"v"}, [edge, above] (const std::vector<const float *>& member, size_t i) {
                const float a = member[0][i];
                return std::isnan(a) ? -1 : (above ? a > edge : a < edge) ? 1 : 0;
            });
        };
        return x;
    }
}

std::vector<Template> chanceTemplates(const std::string& model) {
    std::vector<Template> out;
    const auto * def = GfsModels::find(model);
    if (def == nullptr) {
        return out;
    }
    for (const auto& id : def->ensemble.chances) {
        const auto * f = fieldOf(id);
        if (f == nullptr) {
            continue;
        }
        Template t{f->id, f->title, {{"limit", f->label, f->unit, f->choices, f->standard}}};
        if (f->kind == Kind::Rain) {
            t.settings.push_back({"hours", "in", "hours", rainHours, std::string{f->id} == "rain_under" ? 120.0 : 24.0});
        }
        out.push_back(std::move(t));
    }
    return out;
}

void addChanceGenerators() {
    for (const auto& def : GfsModels::all()) {
        for (const auto& id : def.ensemble.chances) {
            const auto * f = fieldOf(id);
            if (f == nullptr) {
                continue;
            }
            const std::string model = def.id;
            const Field field = *f;
            auto make = [model, field] (const std::vector<double>& v) { return chanceChart(model, field, v); };
            generators()[model + "|" + field.id] = make;
            if (model == "GEFS") {   // (the GEFS's charts had the plain ids first: a view saved then still opens)
                generators()[field.id] = make;
            }
        }
    }
}

std::vector<std::string> chanceFieldIds() {
    std::vector<std::string> out;
    for (const auto& f : fields()) {
        out.push_back(f.id);
    }
    return out;
}

}  // namespace detail
}  // namespace GfsChart
