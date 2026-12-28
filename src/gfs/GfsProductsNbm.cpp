// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

// The National Blend of Models (NBM), and the real-time and unrestricted mesoscale analyses (RTMA, URMA) that share its way of reading the files.
#include "gfs/GfsChartInternal.h"
#include <array>
#include <atomic>
#include <thread>
#include <QTimeZone>
#include "gfs/AirNowLoader.h"
#include "gfs/GrossScore.h"
#include "gfs/GfsNormals.h"
#include "gfs/GfsRainClimate.h"
#include <regex>

namespace GfsChart {
namespace detail {

void nbmProducts(std::vector<Product>& p) {
// ---- the National Blend of Models: the plain field of each (NWS's blend of many models, 2.5 km over the contiguous United States)
const auto nbmWant = [] (const std::string& key, const char * variable, const char * level, const std::string& forecast, const std::string& detail = "") {
    return GfsData::Want{key, variable, level, forecast, detail};
};
const auto atHour = [] (int hour) { return std::to_string(hour) + " hour fcst"; };
const auto window = [] (int hour, int length, const char * kind) { return std::to_string(hour - length) + "-" + std::to_string(hour) + " hour " + kind + " fcst"; };
// wind from its speed and direction: u and v in m/s as the barbs and the speed fills want them
const auto windComponents = [] (Grids& g, const Context&) {
    auto u = g["ws"], v = g["ws"];
    const auto& field_ws = valuesOf(g, "ws");   // (looked up once, not at every point)
    const auto& field_wd = valuesOf(g, "wd");   // (looked up once, not at every point)
    for (size_t i = 0; i < u.values.size(); i++) {
        const double speedNow = field_ws[i], from = field_wd[i] * pi / 180.0;
        u.values[i] = static_cast<float>(-speedNow * std::sin(from));
        v.values[i] = static_cast<float>(-speedNow * std::cos(from));
    }
    g["u"] = std::move(u);
    g["v"] = std::move(v);
};
// The mean of the cells within 50 miles (80.5 km) of each cell (a box: the width in cells follows the latitude), where there is a value; a cell with none stays without. The nice outlook's ingredients
// and the gross index's score are smoothed with it (a map of the weather people can plan by, not of every ridge and valley).
const auto smoothMiles = [] (std::vector<float>& v, int rows, int columns, double lat0, double step) {
    const double radiusKm = 80.5;
    const float none = std::numeric_limits<float>::quiet_NaN();
    const int ry = std::max(1, static_cast<int>(std::lround(radiusKm / (111.32 * step))));
    std::vector<float> across(v.size(), none);
    std::vector<double> sum(static_cast<size_t>(std::max(rows, columns)) + 1), number(static_cast<size_t>(std::max(rows, columns)) + 1);
    for (int row = 0; row < rows; row++) {
        const double lat = lat0 - row * step;
        const int rx = std::min(columns / 2, static_cast<int>(std::lround(ry / std::max(0.2, std::cos(lat * pi / 180.0)))));
        for (int column = 0; column < columns; column++) {
            const float value = v[static_cast<size_t>(row) * static_cast<size_t>(columns) + static_cast<size_t>(column)];
            sum[static_cast<size_t>(column) + 1] = sum[static_cast<size_t>(column)] + (std::isnan(value) ? 0.0 : value);
            number[static_cast<size_t>(column) + 1] = number[static_cast<size_t>(column)] + (std::isnan(value) ? 0.0 : 1.0);
        }
        for (int column = 0; column < columns; column++) {
            const int lo = std::max(0, column - rx), hi = std::min(columns - 1, column + rx);
            const double n = number[static_cast<size_t>(hi) + 1] - number[static_cast<size_t>(lo)];
            if (n > 0.0) {
                across[static_cast<size_t>(row) * static_cast<size_t>(columns) + static_cast<size_t>(column)] = static_cast<float>((sum[static_cast<size_t>(hi) + 1] - sum[static_cast<size_t>(lo)]) / n);
            }
        }
    }
    std::vector<float> result(v.size(), none);
    for (int column = 0; column < columns; column++) {
        for (int row = 0; row < rows; row++) {
            const float value = across[static_cast<size_t>(row) * static_cast<size_t>(columns) + static_cast<size_t>(column)];
            sum[static_cast<size_t>(row) + 1] = sum[static_cast<size_t>(row)] + (std::isnan(value) ? 0.0 : value);
            number[static_cast<size_t>(row) + 1] = number[static_cast<size_t>(row)] + (std::isnan(value) ? 0.0 : 1.0);
        }
        for (int row = 0; row < rows; row++) {
            const int lo = std::max(0, row - ry), hi = std::min(rows - 1, row + ry);
            const double n = number[static_cast<size_t>(hi) + 1] - number[static_cast<size_t>(lo)];
            const size_t at = static_cast<size_t>(row) * static_cast<size_t>(columns) + static_cast<size_t>(column);
            if (n > 0.0 && !std::isnan(v[at])) {   // (not past the edge of the data)
                result[at] = static_cast<float>((sum[static_cast<size_t>(hi) + 1] - sum[static_cast<size_t>(lo)]) / n);
            }
        }
    }
    v = std::move(result);
};

const auto nbmSurface = [&] (const char * id, const char * label, const char * variable, const char * level, const Ramp& ramp, const char * title, Quantity quantity, double step) {
    Product x;
    x.source = "NBM";
    x.id = id;
    x.label = label;
    x.needs = [=] (int hour) {
        return std::vector<GfsData::Need>{{hour, nbmWant("f", variable, level, std::to_string(hour) + " hour fcst")}, {hour, nbmWant("ws", "WIND", "10 m above ground", std::to_string(hour) + " hour fcst")},
                                          {hour, nbmWant("wd", "WDIR", "10 m above ground", std::to_string(hour) + " hour fcst")}};
    };
    x.derive = windComponents;
    x.fill = [] (const Grids& g) { return pick(g, "f"); };
    x.ramp = ramp;
    x.fillTitle = title;
    x.quantity = quantity;
    x.legendStep = step;
    x.barbU = "u";
    x.barbV = "v";
    return x;
};
p.push_back(nbmSurface("2m_temp_10m_wnd", "2 m Temperature and 10 m Wind", "TMP", "2 m above ground", temperature(), "2 m temperature", Quantity::Temperature, 5));
p.push_back(nbmSurface("2m_dewp_10m_wnd", "2 m Dewpoint and 10 m Wind", "DPT", "2 m above ground", dewpoint(), "2 m dewpoint", Quantity::Temperature, 5));
p.push_back(nbmSurface("2m_relh_10m_wnd", "2 m Relative Humidity and 10 m Wind", "RH", "2 m above ground", humidity(), "2 m relative humidity (%)", Quantity::Other, 10));
p.push_back(nbmSurface("2m_apparent_temp", "2 m Apparent Temperature and 10 m Wind", "APTMP", "2 m above ground", temperature(), "2 m apparent temperature", Quantity::Temperature, 5));
p.push_back(nbmSurface("total_cloud_cover", "Total Cloud Cover and 10 m Wind", "TCDC", "surface", cloudCover(), "Total cloud cover (%)", Quantity::Other, 10));
{   // the gust is the fill; the barbs are the sustained wind
    auto x = nbmSurface("10m_wnd_gust", "10 m Wind and Gust", "GUST", "10 m above ground", lowWind(), "10 m wind gust (kt)", Quantity::Other, 10);
    x.fill = [] (const Grids& g) { return GfsGrid::scaled(pick(g, "f"), msToKnots); };
    p.push_back(x);
}
// ---- the nice weather outlook (a work in progress): where the daytime weather of a day is the best for being outside, in five levels (Decent, Fair, Nice, Beautiful, Perfect). The idea and the
// levels are those of a published city outlook (not named here); the scoring is our own and is meant to be tuned. A frame is a day: the forecast hour 24 is day 1, 48 day 2 ... 168 day 7. The apparent temperature, dewpoint,
// cloud cover, gusts and chance of rain at the hours of the local daytime (9 to 19 o'clock by the sun, worked out for each cell from its longitude) are scored and put together; a top level also
// needs every ingredient to be good (the gates), and the further the day the lower the level it can reach. The RRFS version (days 1 to 3) also has the near-surface smoke (PM2.5), which can
// cap or remove a level.
for (const std::string source : {"NBM"}) {
    const bool blend = true;
    const int lastDay = 8;
    Product x;
    x.source = source;
    x.id = "nice_weather";
    x.label = "Nice Weather Outlook (hour 24 = day 1)";
    x.periodHours = 24;
    x.validOf = [lastDay] (const QDateTime& initUtc, int hour) {   // the date of the day drawn (the run's date plus the day less one), at 18Z: about midday in the middle of the country
        return QDateTime{initUtc.date().addDays(std::clamp(hour / 24, 1, lastDay) - 1), QTime{18, 0}, QTimeZone::utc()};
    };
    x.mainCycleStep = 6;   // the long hours are made by the main runs
    // Day 1 is the run's own day, 12Z to 12Z (the convention of the SPC's and his day 1): a run before 12Z gives today's daytime, a run after it what is left of today's; day 2 the next ...
    const auto sampleHours = [blend] (int day) {   // the forecast hours that can fall in a cell's daytime of that day, whatever the run's hour: 3-hourly where the model has them, then (the blend) 6-hourly
        std::vector<int> hours;
        for (int f = std::max(3, 24 * (day - 1) - 12); f <= 24 * (day - 1) + 30; f += 3) {   // (the daytime of the day is about 12Z to 04Z the next day, by the sun from the east coast to the west: from a 23Z run, 11 hours
                                                                                          // before the run's 24 (day - 1), from a 00Z run 28 hours after)
            // The blend's 3 hourly hours to 36 are left out: only the 6 hourly ones are read (the user, 2026-11-18: "six hour only for now"). Measured against his levels on 11 days (16 to 18 Nov, days
            // 1 and 2): the same level in +0.75 points more of the cities on average (-1.2 to +2.8), within one level the same (+0.0), 2 to 8% of the cells change level; and days 1 and 2 are
            // 56 and 45 MB lighter (a day of 3 hourly hours is 10 to 12 hours of 11.2 MB). WXQT_NICE_3H brings the 3 hourly hours back (a test; the marks were fitted with them).
            static const bool threeHourly = qEnvironmentVariableIsSet("WXQT_NICE_3H");
            if (!blend || (f <= 36 && threeHourly) || f % 6 == 0) {
                hours.push_back(f);
            }
        }
        return hours;
    };
    x.needs = [=] (int hour) {
        std::vector<GfsData::Need> needs;
        const int day = std::clamp(hour / 24, 1, lastDay);
        for (const int f : sampleHours(day)) {
            const std::string at = std::to_string(f);
            if (blend) {
                needs.push_back({f, nbmWant("a" + at, "APTMP", "2 m above ground", atHour(f))});
                needs.push_back({f, nbmWant("d" + at, "DPT", "2 m above ground", atHour(f))});
                needs.push_back({f, nbmWant("c" + at, "TCDC", "surface", atHour(f))});
                needs.push_back({f, nbmWant("g" + at, "GUST", "10 m above ground", atHour(f))});
                needs.push_back({f, nbmWant("u" + at, "WIND", "10 m above ground", atHour(f))});
                needs.push_back({f, nbmWant("p" + at, "APCP", "surface", window(f, f <= 36 ? 1 : 6, "acc"), "prob >0.254")});
            }
        }
        if (blend) {   // the blend's 12 hour maximum temperature of the day (12Z to 00Z: the afternoon of the country), made into the record of the run where the run is known (GfsData: only the 00Z to 12Z runs have it)
            needs.push_back({24 * day, nbmWant("tx", "TMAX", "2 m above ground", "tmax-day:" + std::to_string(day))});
            needs.push_back({24 * day, nbmWant("pp", "APCP", "surface", "pop12-day:" + std::to_string(day), "prob >0.254")});   // the blend's 12 hour chance of precipitation of the same window (like the 12 hour chance of the forecasts)
        }
        return needs;
    };
    x.derive = [=] (Grids& g, const Context& context) {
        const int day = std::clamp(context.hour / 24, 1, lastDay);
        const auto hours = sampleHours(day);
        const auto& shape = g["a" + std::to_string(hours.front())];
        GfsGrid::Grid level = shape;
        const QDate runDate = QDate::fromString(QString::fromStdString(context.run.date), "yyyyMMdd");
        const double runHours = QDate{1970, 1, 1}.daysTo(runDate) * 24.0 + std::atoi(context.run.cycle.c_str());
        const auto ramp = [] (double v, double good, double bad) { return std::clamp((bad - v) / (bad - good), 0.0, 1.0); };   // 1 at `good`, 0 at `bad` (either way round)
        // the curves of the ingredients' scores (0 to 1): a flat top where the weather is no bother, a steepening loss, and a floor or an end. Shaped by what a published city outlook's scores show of
        // how people take each (their numbers, read as curves, not copied rules).
        using Curve = std::vector<std::pair<double, double>>;
        const auto along = [] (const Curve& curve, double v) {
            if (v <= curve.front().first) {
                return curve.front().second;
            }
            for (size_t i = 1; i < curve.size(); i++) {
                if (v <= curve[i].first) {
                    const double f = (v - curve[i - 1].first) / (curve[i].first - curve[i - 1].first);
                    return curve[i - 1].second + f * (curve[i].second - curve[i - 1].second);
                }
            }
            return curve.back().second;
        };
        static const Curve skyCurve{{0, 1.0}, {12, 1.0}, {16, 0.994}, {20, 0.967}, {24, 0.94}, {28, 0.913}, {32, 0.88}, {36, 0.84}, {40, 0.80}, {44, 0.76}, {48, 0.72}, {52, 0.66}, {56, 0.58}, {60, 0.50}, {64, 0.421}, {68, 0.34}, {72, 0.274}, {76, 0.22}, {80, 0.167}, {84, 0.113}, {88, 0.08}, {92, 0.053}, {96, 0.027}, {100, 0.0}};   // by the cloud cover, % (read off his scores: one curve for every city, 100 to 12% cloud, 50 at 60%, 0 at 100%)
        static const Curve rainCurve{{0, 1.0}, {4, 1.0}, {6, 0.90}, {8, 0.72}, {10, 0.55}, {13, 0.33}, {15, 0.23}, {18, 0.13}, {22, 0.05}, {28, 0.0}};                           // by the chance of rain, %
        // the rain score of the day from its chance (his scale, smoothed first: a step is not smoothed into a ramp): a step from 5 to 11% (the user, 2026-11-17: "a change from 5% to 10% is large"; his
        // score is 60 there on average, 96 below, over 15 states and 7 days), then the curve above. Held out a day at a time the rain score is 0.5 closer to his (error 18.9 to 18.4), 5 to 30% has no bias (+6.7 before)
        const auto rainScore = [&] (float chance) -> double {
            if (std::isnan(chance)) {
                return std::numeric_limits<double>::quiet_NaN();
            }
            return chance < 5.0f ? 1.0 : chance < 11.0f ? 0.60 : std::min(0.60, static_cast<double>(along(rainCurve, chance)));
        };
        static const Curve dewCurve{{0, 0.5}, {30, 0.5}, {40, 0.90}, {50, 1.0}, {60, 1.0}, {61, 0.939}, {62, 0.884}, {63, 0.824}, {64, 0.765}, {65, 0.708}, {66, 0.637}, {67, 0.563}, {68, 0.5}, {69, 0.423}, {70, 0.351}, {71, 0.306}, {72, 0.251}, {73, 0.194}, {74, 0.171}, {80, 0.05}, {84, 0.0}};   // by the dewpoint, F (read off his scores: nothing under 30 F is 50, 90 at 40, 100 from 50 to 60, then 6 points a degree to 50 at 68; the same at every city)
        static const Curve sustainedCurve{{0, 1.0}, {8, 1.0}, {9, 0.981}, {10, 0.959}, {11, 0.939}, {12, 0.917}, {13, 0.895}, {14, 0.875}, {15, 0.857}, {16, 0.80}, {17, 0.732}, {18, 0.684}, {19, 0.633}, {20, 0.582}, {21, 0.52}, {22, 0.454}, {23, 0.388}, {24, 0.329}, {25, 0.268}, {26, 0.20}, {27, 0.141}, {28, 0.065}, {29, 0.016}, {30, 0.0}};   // by the sustained wind, mph (read off his scores)
        static const Curve gustCurve{{0, 1.0}, {19.9, 1.0}, {20.5, 0.78}, {29.9, 0.78}, {30.6, 0.565}, {60, 0.545}};   // times, by the gust, mph: his two steps, the gust factor 0.78 from 20 mph and 0.57 from 31
        static const Curve coldCurve{{0, 0.0}, {10, 0.06}, {20, 0.17}, {23, 0.23}, {29, 0.375}, {35, 0.51}, {41, 0.68}, {46, 0.84}, {50, 0.91}, {56.5, 1.0}};   // by the apparent temperature of a cold day, F (his: 23 F is 23 of 100, 35 F 51, 41 F 68, 47 F 83, whatever is normal for the place)
        // the cold side, relative: his score against his high under the normal high (the 5 km NCEI normal is his), where the cold of the day itself does not bind (the south: 82 of 100 at 8 F under, 56 at 14, 32 at 20)
        static const Curve coldBelowCurve{{-40, 0.0}, {-26, 0.08}, {-22.5, 0.22}, {-19.5, 0.32}, {-16.5, 0.44}, {-13.5, 0.56}, {-10.5, 0.70}, {-7.5, 0.82}, {-4.5, 0.93}, {-2, 1.0}};
        // what his temperature score is over ours (points of 100), by the day's high over the place's normal high: the two curves above were read off flat states, and the same table for his 24,000 city days of 15
        // states over three days (leave one day out: the error 10.3 / 10.3 / 11.9 down to 9.7 / 9.5 / 11.1) shows his very cold days 15-30 points lower than ours and his warm days (over by 6 or more) 6-10 higher
        static const Curve normalFix{{-30, -34}, {-23.8, -34}, {-21.2, -23}, {-18.8, -16}, {-16.2, -14}, {-13.8, -8}, {-11.2, -4}, {-8.8, -1}, {-6.2, 1}, {-3.8, 3}, {-1.2, 3.5}, {1.2, 3}, {3.8, 3}, {6.2, 4.4}, {8.8, 6}, {11.2, 9.7}, {13.8, 10}, {30, 10}};
        static const Curve warmCurve{{-20, 0.94}, {1, 0.92}, {4, 0.88}, {7, 0.84}, {7.3, 0.56}, {10, 0.47}, {13, 0.36}, {16, 0.20}, {22, 0.0}};   // by the day's high over the normal high, F (his, in the flat states: 90 of 100 at the normal, 84 at 7 F over, then a step to 56 within a third of a degree, 47 at 10 over and 20 at 16)
        // his normal high less ours (degrees F), what his temperature scores imply at 14,000 of his cities, interpolated to a 1 degree grid (latitude 24 to 50 north, longitude 125 to 66 west): his normals run
        // 3 F over ours on the whole and differ by state (5 to 6 in the south east, 1 to 2 in the plains, -3 in Minnesota); cities held out are placed to 1.4 F by their neighbours' offsets
        static const float normalOffset[27][60] = {
            {-4.0f, -4.0f, -4.0f, -4.2f, -4.2f, -4.2f, -4.1f, -4.2f, -4.2f, 0.2f, -1.1f, -4.5f, -4.4f, -4.4f, -4.3f, -3.7f, -3.4f, -2.2f, -1.6f, 0.7f, 2.6f, 2.8f, 2.8f, 2.8f, 2.8f, 2.8f, 2.3f, 0.3f, 0.7f, 2.3f, 3.2f, 3.3f, 3.3f, 3.3f, 10.8f, 7.9f, 6.7f, -1.2f, -7.3f, -8.0f, -8.7f, -9.3f, -9.8f, -10.0f, -9.8f, -8.8f, -7.9f, -7.8f, -7.8f, -7.8f, -7.8f, -7.8f, -7.9f, -7.9f, -7.9f, -7.9f, -7.9f, -7.9f, -7.9f, -7.9f},
            {-2.5f, -4.0f, -4.0f, -4.2f, -4.2f, -4.2f, -4.1f, -4.1f, -4.2f, 1.1f, 0.3f, -4.5f, -4.3f, -4.4f, -4.3f, -4.3f, -3.4f, -2.2f, -1.5f, -1.2f, 0.8f, 2.7f, 2.8f, 2.8f, 2.8f, 2.8f, 2.8f, 0.3f, 2.0f, 3.3f, 3.4f, 3.4f, 3.4f, 12.8f, 10.9f, 7.9f, 7.7f, 5.0f, -6.2f, -6.6f, -6.8f, -7.6f, -9.0f, -9.5f, -9.3f, -7.4f, -7.4f, -7.6f, -7.7f, -7.7f, -7.8f, -7.8f, -7.8f, -7.8f, -7.5f, -7.5f, -7.5f, -7.5f, -7.5f, -6.2f},
            {2.0f, -3.2f, -4.0f, -4.0f, -4.2f, -4.2f, -4.2f, -4.1f, -4.2f, 1.1f, 0.8f, -4.2f, -4.5f, -4.4f, -4.3f, -4.2f, -3.5f, -2.1f, -1.5f, -1.5f, 0.2f, 1.3f, 2.7f, 2.8f, 2.8f, 2.8f, 2.8f, 0.3f, 5.1f, 3.7f, 3.5f, 3.4f, 0.0f, 11.4f, 12.6f, 7.9f, 7.6f, 6.1f, -1.5f, -5.1f, -6.1f, -5.9f, -5.1f, -4.2f, -5.1f, -5.6f, -6.7f, -7.4f, -7.2f, -7.3f, -7.4f, -7.4f, -7.4f, -7.4f, -7.4f, -7.4f, -6.9f, -5.7f, -5.3f, -4.8f},
            {2.0f, 0.7f, -4.0f, -4.0f, -4.2f, -4.2f, -4.2f, -4.1f, -4.2f, 0.2f, 2.1f, -2.9f, -4.5f, -4.4f, -4.3f, -4.2f, -4.0f, -1.8f, -1.4f, -1.4f, -1.0f, 0.7f, 1.8f, 2.8f, 2.6f, 2.8f, 2.8f, 1.9f, 4.9f, 8.0f, 0.6f, -1.5f, 1.0f, 8.6f, 12.9f, 8.0f, 7.3f, 4.9f, -1.5f, -2.0f, -4.7f, -4.9f, -4.3f, -4.4f, -4.1f, -4.7f, -5.8f, -5.9f, -5.9f, -6.0f, -6.0f, -6.0f, -6.0f, -6.0f, -6.0f, -5.9f, -4.8f, -4.6f, -4.5f, -4.5f},
            {2.5f, 2.2f, -2.0f, -4.0f, -4.0f, -4.2f, -4.2f, -4.1f, -4.2f, 0.2f, 4.8f, -1.1f, -4.2f, -4.7f, -4.3f, -4.0f, -4.0f, -1.7f, -1.2f, -1.3f, -1.1f, -0.0f, 1.3f, 2.5f, 2.6f, 2.2f, 2.2f, 2.1f, 3.6f, 3.2f, -3.3f, 0.9f, 0.7f, 6.0f, 14.3f, 8.1f, 4.6f, 2.6f, 1.5f, -1.4f, -3.6f, -5.2f, -3.4f, -2.0f, -4.1f, -4.4f, -4.1f, -4.1f, -4.6f, -4.6f, -4.6f, -4.9f, -4.9f, -5.2f, -4.5f, -4.5f, -4.5f, -4.5f, -4.5f, -4.5f},
            {2.5f, 2.1f, 1.9f, -3.0f, -4.0f, -4.2f, -4.2f, -4.2f, -4.2f, -0.7f, 4.8f, 0.8f, -3.5f, -4.5f, -4.3f, -4.1f, -4.0f, -1.8f, -1.1f, -1.3f, -0.5f, -0.2f, 0.0f, 2.0f, 2.8f, 2.3f, 1.0f, 0.9f, 1.5f, -2.5f, -1.3f, 3.2f, -0.7f, 1.5f, 12.3f, 8.5f, 2.0f, 2.4f, 2.7f, -0.6f, -3.4f, -4.3f, -2.8f, -0.2f, -3.4f, -4.0f, -4.0f, -4.0f, -4.0f, -4.0f, -4.0f, -4.2f, -4.3f, -4.5f, -4.5f, -4.5f, -4.5f, -4.5f, -4.5f, -4.7f},
            {2.4f, 2.5f, 2.1f, 2.1f, -3.4f, -4.0f, -4.2f, -4.2f, -4.2f, -0.7f, 4.7f, 3.9f, -2.9f, -4.2f, -4.6f, -4.1f, -4.0f, -1.6f, -1.4f, -1.4f, -1.2f, -1.7f, -1.4f, -0.3f, 1.8f, 0.4f, -0.4f, 1.6f, 1.8f, 1.9f, 1.0f, -1.2f, 0.2f, -0.5f, 2.3f, 2.9f, 4.2f, 3.3f, 3.0f, 1.2f, -3.0f, -1.3f, -1.4f, 1.6f, 0.5f, -0.4f, -2.6f, -3.3f, -3.7f, -2.6f, -3.2f, -4.0f, -4.5f, -4.5f, -4.5f, -4.5f, -4.5f, -4.7f, -4.6f, -4.6f},
            {2.3f, 2.4f, 2.5f, 2.1f, 1.0f, -3.8f, -4.0f, -4.2f, -4.1f, 0.4f, 4.7f, 4.6f, -1.8f, -3.3f, -4.9f, -4.1f, -4.0f, -1.3f, -0.9f, -1.5f, -2.6f, -1.0f, -0.2f, 0.2f, 1.7f, 3.0f, 2.2f, 3.3f, 4.2f, 3.3f, 2.9f, 2.4f, 1.8f, 3.0f, 2.7f, 3.1f, 4.4f, 5.2f, 4.8f, 4.5f, 5.1f, 4.1f, 3.8f, 1.7f, 0.8f, 0.5f, -0.3f, -0.4f, -1.4f, -3.5f, -3.8f, -4.2f, -4.5f, -4.5f, -4.5f, -4.5f, -4.7f, -4.6f, -4.6f, -4.5f},
            {2.6f, 2.3f, 2.4f, 2.5f, 2.2f, -0.1f, -3.5f, -4.2f, -4.2f, -0.3f, 4.7f, 5.1f, 1.6f, -1.1f, -0.2f, -3.4f, -3.1f, -2.7f, -3.3f, -2.1f, -3.5f, 0.3f, 1.4f, 2.1f, 3.2f, 4.3f, 4.7f, 5.3f, 4.4f, 5.5f, 3.4f, 3.3f, 4.1f, 6.1f, 5.5f, 3.8f, 4.3f, 6.1f, 6.6f, 5.2f, 7.8f, 8.0f, 7.0f, 5.2f, 0.6f, 0.1f, -0.3f, -1.1f, -3.5f, -3.2f, -4.1f, -4.5f, -4.5f, -4.5f, -4.5f, -4.6f, -4.6f, -4.5f, -4.5f, -4.5f},
            {2.0f, 2.5f, 2.3f, 2.4f, 2.6f, 2.0f, -0.6f, 1.6f, -5.4f, 1.3f, 4.2f, 5.2f, 3.9f, 4.2f, 3.9f, 0.5f, 0.1f, -6.2f, -3.8f, -4.0f, 0.2f, 2.5f, 0.7f, 1.8f, 3.1f, 4.3f, 5.0f, 4.6f, 4.0f, 3.5f, 3.5f, 3.8f, 4.7f, 6.0f, 6.2f, 5.2f, 5.5f, 7.0f, 4.5f, 6.3f, 6.7f, 7.5f, 8.0f, 5.8f, 3.1f, 2.9f, -0.9f, -3.6f, -3.2f, -4.0f, -4.2f, -4.5f, -4.5f, -4.7f, -4.6f, -4.5f, -4.5f, -4.4f, -4.4f, -4.4f},
            {0.8f, 1.8f, 2.1f, 2.6f, 2.2f, 2.9f, 2.0f, -1.0f, -1.4f, -2.2f, 5.5f, 4.8f, -0.5f, 2.1f, -2.8f, -5.0f, -5.5f, -1.9f, -1.4f, -2.4f, 1.1f, 2.1f, 0.7f, 0.9f, 1.8f, 3.2f, 3.6f, 3.9f, 3.0f, 3.8f, 3.7f, 4.1f, 5.3f, 7.1f, 6.1f, 5.9f, 5.8f, 5.7f, 4.7f, 3.7f, 6.7f, 7.5f, 6.3f, 6.6f, 5.6f, 4.8f, -0.7f, -3.4f, 0.0f, -4.2f, -4.4f, -4.6f, -4.6f, -4.6f, -4.4f, -4.4f, -4.4f, -4.4f, -4.4f, -5.1f},
            {0.8f, 1.0f, 0.9f, 2.4f, 3.1f, 2.2f, -0.9f, 1.1f, -0.9f, 0.9f, 8.0f, 2.6f, -5.1f, -3.1f, -4.9f, -3.5f, -1.7f, 0.1f, -0.2f, -0.8f, 2.5f, 3.5f, 1.4f, 1.1f, 1.1f, 1.8f, 1.2f, 1.4f, 2.0f, 4.3f, 4.7f, 4.1f, 4.8f, 6.4f, 7.2f, 5.7f, 11.1f, 7.5f, 13.8f, 9.8f, 8.2f, 2.0f, 4.9f, 7.7f, 6.4f, 7.0f, 5.3f, 2.5f, 2.6f, -1.1f, -4.5f, -4.6f, -4.5f, -4.5f, -4.4f, -4.4f, -4.4f, -5.0f, -5.1f, -5.3f},
            {0.7f, 0.9f, 1.1f, 0.9f, 2.5f, 6.1f, 7.5f, 2.7f, 8.5f, 5.6f, 9.7f, 5.2f, -2.0f, -2.7f, -3.1f, -1.3f, -1.0f, 0.4f, 0.3f, -1.8f, -1.2f, 3.5f, 2.4f, 2.3f, 2.0f, 1.3f, 1.4f, 1.7f, 2.1f, 3.6f, 4.8f, 4.0f, 3.3f, 4.3f, 6.1f, 6.7f, 5.3f, 6.5f, 14.5f, 8.4f, 3.6f, 6.7f, 5.5f, 3.3f, 5.4f, 8.3f, 6.6f, 6.0f, 4.0f, -2.8f, -4.6f, -4.6f, -4.5f, -4.5f, -4.5f, -4.5f, -4.6f, -5.0f, -5.0f, -5.8f},
            {0.5f, 1.6f, 1.1f, 2.8f, 6.7f, 7.0f, 8.2f, 1.5f, 7.2f, 7.1f, 7.4f, 11.3f, -0.1f, -1.8f, -3.0f, -0.1f, 2.6f, 2.2f, 0.5f, -3.2f, 2.1f, 3.4f, 2.2f, 1.2f, 1.0f, 1.1f, 1.5f, 2.0f, 2.1f, 2.5f, 2.8f, 2.9f, 2.9f, 2.9f, 3.6f, 4.7f, 5.4f, 3.8f, 4.4f, 4.3f, 6.1f, 5.5f, 5.4f, 4.4f, 2.5f, 6.4f, 8.2f, 5.6f, 6.0f, 3.6f, 0.8f, -0.1f, 0.5f, 1.0f, 5.2f, 10.3f, -0.2f, -5.0f, -5.3f, -5.9f},
            {-0.4f, -0.3f, 1.4f, 5.4f, 8.6f, 4.4f, -5.4f, 1.1f, 2.9f, 3.4f, 2.4f, 1.0f, -3.4f, -4.6f, -3.4f, 1.6f, 1.4f, 2.6f, -1.5f, -1.2f, 5.9f, 5.0f, 3.3f, 1.3f, 0.9f, -0.0f, 1.0f, 1.9f, 1.8f, 2.0f, 1.9f, 2.3f, 4.0f, 3.2f, 4.0f, 4.5f, 4.8f, 4.9f, 5.1f, 4.5f, 4.7f, 6.9f, 6.8f, 6.9f, 4.8f, 2.9f, 5.1f, 8.1f, 6.4f, 10.0f, 0.7f, 1.1f, 6.7f, 13.9f, 12.4f, 0.4f, -2.9f, -5.0f, -5.9f, -5.9f},
            {0.5f, 1.0f, 3.7f, 8.9f, 8.1f, -2.6f, 4.3f, 4.7f, 4.1f, 2.0f, -0.2f, 2.4f, -0.4f, -0.9f, 0.2f, 2.9f, 6.8f, 7.8f, 2.8f, -0.4f, 5.4f, 4.1f, 2.1f, 1.1f, -0.2f, -0.4f, 0.7f, 0.9f, 0.9f, 1.7f, 1.9f, 1.5f, 1.8f, 1.9f, 4.3f, 4.2f, 3.6f, 2.3f, 3.3f, 3.2f, 3.1f, 3.8f, 4.5f, 5.9f, 7.2f, 3.5f, 5.4f, 6.1f, 6.5f, 15.5f, 15.5f, 15.5f, 11.0f, 5.7f, -0.5f, -0.4f, -5.0f, -5.9f, -5.9f, -5.8f},
            {-0.4f, -0.3f, 3.6f, 9.8f, 2.9f, 4.2f, 4.6f, 5.9f, 4.6f, 2.4f, 1.2f, 1.8f, 1.7f, 1.5f, 0.6f, 1.6f, 4.5f, 5.0f, 2.7f, -0.3f, 9.9f, 7.5f, 2.3f, 1.8f, 0.6f, -1.4f, -1.1f, -0.2f, -0.4f, 0.0f, 1.0f, 0.5f, 0.2f, 0.3f, 1.7f, 2.9f, 1.4f, 1.3f, 1.5f, 1.7f, 1.3f, 2.3f, 3.0f, 3.5f, 3.9f, 7.0f, 3.8f, 5.4f, 5.4f, 1.9f, 7.4f, 0.2f, -2.4f, -2.8f, 3.4f, -4.6f, -5.8f, -5.8f, -5.8f, -5.7f},
            {1.7f, 5.3f, 3.7f, 6.6f, 3.0f, 3.3f, 5.1f, 6.0f, 5.4f, 3.7f, 0.5f, 2.5f, 2.0f, 3.5f, -0.5f, 0.9f, 2.2f, 3.9f, 2.2f, 2.0f, 5.5f, 5.9f, 1.2f, 0.5f, -0.2f, -1.9f, -1.4f, -1.3f, -1.4f, -1.2f, -1.2f, -1.1f, -0.7f, -0.6f, 1.2f, 1.9f, 0.9f, 1.0f, 0.9f, 0.4f, 1.2f, 1.4f, 1.6f, 0.2f, 1.1f, 3.9f, 5.6f, 3.5f, 3.2f, 1.3f, 3.3f, 1.0f, 1.1f, 6.4f, -1.1f, -5.1f, -5.8f, -5.7f, -5.6f, -5.6f},
            {-0.2f, -0.5f, 4.3f, 1.5f, 3.3f, 4.3f, 5.9f, 6.5f, 6.4f, 5.2f, 5.0f, 4.3f, 4.0f, 1.3f, 0.0f, 0.6f, 2.3f, 2.9f, 3.0f, 3.2f, 5.2f, 3.6f, 1.4f, -1.5f, -1.0f, -0.8f, -1.5f, -2.1f, -1.5f, -1.6f, -2.5f, -1.0f, -1.7f, -0.6f, 0.0f, 0.5f, 1.0f, 1.0f, 1.0f, 0.9f, 0.9f, 1.4f, 0.2f, 1.8f, 3.8f, -1.2f, -2.9f, -2.7f, 3.2f, 1.5f, 0.3f, 1.1f, -5.0f, -4.8f, -2.4f, -4.6f, -5.0f, -5.1f, -5.1f, -5.1f},
            {-0.5f, 0.6f, 4.9f, 2.6f, 1.1f, 3.3f, 6.7f, 7.0f, 8.1f, 8.6f, 7.1f, 4.9f, 5.3f, 4.6f, 3.0f, 2.0f, 3.0f, 3.5f, 4.5f, 4.6f, 4.2f, 1.0f, 0.3f, -0.1f, -0.6f, -0.7f, -0.8f, -1.7f, -2.0f, -2.5f, -3.2f, -2.4f, -2.2f, -1.6f, -0.3f, -0.0f, 1.0f, 1.0f, 1.0f, 0.7f, 1.4f, 1.0f, 0.3f, 0.5f, 1.7f, -1.7f, -2.3f, -2.5f, -2.5f, -0.7f, -4.4f, -4.3f, -4.5f, -5.7f, -4.6f, -5.2f, -4.8f, -4.6f, -4.8f, -4.8f},
            {-1.4f, -0.8f, 4.0f, -0.4f, -0.1f, 3.1f, 4.2f, 5.4f, 7.0f, 6.5f, 4.6f, 4.1f, 4.8f, 5.0f, 5.2f, 4.7f, 4.0f, 2.9f, 2.7f, 2.4f, 0.1f, -0.9f, 1.9f, 0.9f, 0.1f, 0.0f, -0.4f, -1.9f, -3.0f, -3.2f, -3.0f, -2.7f, -2.8f, -2.6f, -2.0f, -0.4f, 1.0f, 1.0f, 1.0f, 0.9f, 1.1f, 0.5f, 0.3f, 0.3f, -1.6f, -1.7f, -1.8f, -2.4f, -2.5f, -4.4f, -4.4f, -4.4f, -4.4f, -4.9f, -4.6f, -4.8f, -5.1f, -5.1f, -4.8f, -4.6f},
            {-2.9f, -2.6f, 3.5f, 1.9f, 2.6f, 3.5f, 4.2f, 1.9f, 0.9f, 2.7f, 3.8f, 4.3f, 6.1f, 6.9f, 6.5f, 6.5f, 6.2f, 4.0f, 2.4f, 2.1f, 0.5f, 0.2f, 0.4f, -0.8f, -1.7f, -2.3f, -1.5f, -2.6f, -3.2f, -2.5f, -2.7f, -2.7f, -2.7f, -2.7f, -2.7f, -2.3f, 1.0f, 1.0f, 1.0f, 1.1f, 0.6f, 0.5f, 0.3f, 0.3f, -1.6f, -1.7f, -1.7f, -2.3f, -2.4f, -4.4f, -4.4f, -4.4f, -4.4f, -4.3f, -4.6f, -4.8f, -5.1f, -5.1f, -5.1f, -5.0f},
            {-5.3f, -5.1f, 0.2f, 2.0f, 1.8f, 3.6f, 4.9f, 6.0f, 4.8f, 5.8f, 5.1f, 4.5f, 5.7f, 6.0f, 6.1f, 6.3f, 6.5f, 5.3f, 2.9f, 2.4f, 2.7f, 1.1f, -0.3f, -0.8f, -1.1f, -1.0f, -1.6f, -1.8f, -2.4f, -2.7f, -2.6f, -2.6f, -2.7f, -2.7f, -2.7f, -2.7f, -2.4f, 1.0f, 1.0f, 0.7f, 0.6f, 0.5f, 0.4f, -0.2f, -1.7f, -1.7f, -1.7f, -2.3f, -2.6f, -4.4f, -4.4f, -4.4f, -4.4f, -4.3f, -4.6f, -4.8f, -4.8f, -5.1f, -5.1f, -5.1f},
            {-4.6f, -4.5f, -0.9f, 1.0f, -1.6f, -0.2f, 1.5f, 1.6f, 1.6f, 1.3f, 2.7f, 3.8f, 4.7f, 5.0f, 4.5f, 3.0f, 4.9f, 3.7f, 1.2f, 1.8f, 4.6f, 1.6f, -0.3f, -1.2f, -1.1f, -1.1f, -1.3f, -1.4f, -2.0f, -2.4f, -2.6f, -2.6f, -2.6f, -2.6f, -2.7f, -2.7f, -2.6f, -1.6f, 1.1f, 0.6f, 0.5f, 0.5f, 0.4f, -1.0f, -1.7f, -1.7f, -1.7f, -1.7f, -2.8f, -4.4f, -4.4f, -4.4f, -4.4f, -4.3f, -4.6f, -4.7f, -4.8f, -4.8f, -5.1f, -5.1f},
            {-3.6f, -2.9f, -0.5f, 2.1f, -0.4f, -2.8f, -0.1f, 0.2f, 2.4f, 1.4f, 1.2f, 3.6f, 4.4f, 6.0f, 4.2f, 3.3f, 3.2f, 2.0f, 1.8f, 2.1f, 2.8f, 0.9f, 0.1f, -0.4f, -0.8f, -1.0f, -1.2f, -1.3f, -1.5f, -2.3f, -2.5f, -2.6f, -2.6f, -2.6f, -2.6f, -2.7f, -2.6f, -2.6f, -0.7f, 0.6f, 0.5f, 0.5f, 0.4f, -1.2f, -1.7f, -1.7f, -1.7f, -1.7f, -3.0f, -4.4f, -4.4f, -4.4f, -4.4f, -4.2f, -4.5f, -4.7f, -4.8f, -4.8f, -4.8f, -5.1f},
            {-0.5f, 2.8f, 2.5f, 3.0f, 2.1f, -0.2f, -0.1f, 0.7f, 2.5f, 2.0f, 2.1f, 3.9f, 4.7f, 4.7f, 3.8f, 3.6f, 3.3f, 2.1f, 1.9f, 2.2f, 2.1f, 1.0f, 0.7f, 0.3f, -0.2f, -0.7f, -0.9f, -1.2f, -1.3f, -1.7f, -2.3f, -2.5f, -2.6f, -2.6f, -2.6f, -2.6f, -2.6f, -2.7f, -2.6f, 0.6f, 0.5f, 0.5f, 0.4f, -1.7f, -1.7f, -1.7f, -1.7f, -2.4f, -3.2f, -4.4f, -4.4f, -4.4f, -4.4f, -4.3f, -4.5f, -4.7f, -4.8f, -4.8f, -4.8f, -4.8f},
            {3.1f, 4.0f, 3.5f, 3.6f, 3.5f, 2.5f, 0.7f, 0.7f, 2.1f, 2.5f, 2.7f, 4.1f, 4.6f, 4.5f, 4.4f, 4.1f, 3.9f, 2.6f, 1.6f, 1.7f, 2.1f, 1.0f, 0.8f, 0.6f, 0.3f, -0.2f, -0.7f, -0.8f, -1.0f, -1.3f, -1.8f, -2.1f, -2.5f, -2.6f, -2.6f, -2.6f, -2.6f, -2.6f, -2.6f, -2.0f, 0.5f, 0.4f, -0.5f, -1.7f, -1.7f, -1.7f, -1.7f, -2.6f, -3.5f, -4.4f, -4.4f, -4.4f, -4.4f, -4.5f, -4.4f, -4.6f, -4.7f, -4.8f, -4.8f, -4.8f}};
        const auto normalOffsetAt = [] (double lon, double lat) {
            const double fy = std::clamp(lat - 24.0, 0.0, 25.999), fx = std::clamp(lon + 125.0, 0.0, 58.999);
            const int y = static_cast<int>(fy), x = static_cast<int>(fx);
            const double ty = fy - y, tx = fx - x;
            return std::clamp((1.0 - ty) * ((1.0 - tx) * normalOffset[y][x] + tx * normalOffset[y][x + 1]) + ty * ((1.0 - tx) * normalOffset[y + 1][x] + tx * normalOffset[y + 1][x + 1]), -6.0, 8.0);
        };
        // the blend's values on his scale: what his weather is on average where the blend has the value (42,000 city days; his sources differ from the blend's: his cloud is 20 points over at 8%, his wind 6 mph over in calm,
        // the gusts flatten above 20 mph)
        static const Curve cloudToHis{{0, 3}, {2.5, 6.2}, {7.5, 20.8}, {12.5, 28}, {17.5, 33.2}, {25, 39.8}, {35, 49.1}, {45, 51.6}, {55, 64.7}, {65, 72.7}, {75, 83.2}, {85, 91.6}, {95, 95.6}, {100, 100}};
        static const Curve windToHis{{0, 6.5}, {1, 7.1}, {2.5, 8.2}, {3.5, 8.8}, {4.5, 9.9}, {5.5, 11.3}, {7, 12.4}, {9, 14.5}, {11, 16.7}, {13.5, 18.3}, {17.5, 21.9}, {25, 28}, {35, 36}};
        static const Curve gustToHis{{0, 11}, {4, 12.7}, {10, 14.5}, {14, 19.6}, {18, 25.6}, {22, 28.3}, {26, 29.8}, {30, 31.2}, {36, 35.8}, {60, 60}};
        static const Curve heatCurve{{0, 1.0}, {85, 1.0}, {86, 0.963}, {87, 0.925}, {88, 0.883}, {89, 0.841}, {90, 0.805}, {91, 0.759}, {95, 0.55}, {100, 0.2}, {105, 0.0}};   // by the day's high (feels like), F (his: full marks to 85, then 4 points a degree to 76 at 91; above that is a guess: his week had none)
        // the climate adjusted version: the normal of the place for the day (the 1991-2020 daily mean near the surface, 2.5 degrees: its high taken as 9 F above it) moves the comfortable
        // range up half way where the normal high is above its middle (an 85 F normal high: 64 + 10.5, 59 to 74 F becomes 67 to 82 F); a cold normal does not move it down
        GfsGrid::Grid normal;
        bool haveNormal = false;
        // the contiguous states have NOAA's own normal high of the day, 5 km (GfsNormals: 15 small files the first time, 2.6 MB kept): his normal, to within a degree or two. The reanalysis one
        // (2.5 degrees, its mean taken 9 F under the high, 3 F cold on the whole) stays for the rest of the world and for a place the 5 km grid does not hold
        GfsNormals::Day normalDay;
        bool haveNcei = false;
        {
            auto t = QDateTime::fromString(QString::fromStdString(context.run.id()), "yyyyMMddHH");
            t.setTimeZone(QTimeZone::utc());
            t = t.addSecs(context.hour * 3600);
            std::string why;
            haveNcei = GfsNormals::shared().prepare(GfsNormals::Kind::High, why);
            normalDay = GfsNormals::day(t.date().month(), t.date().day());
            if (context.climate) {
                haveNormal = context.climate->at(GfsClimate::surfaceTemperature(), GfsClimate::dayIndex(t.date().year(), t.date().month(), t.date().day()), normal, why);
            }
        }
        // the ingredients of each cell, which are smoothed over a radius of 50 miles before the levels are made of them (a map of the weather people can plan by, not of every ridge and valley)
        const float none = std::numeric_limits<float>::quiet_NaN();
        const size_t cells = shape.values.size();
        std::vector<float> cHt(cells, none), cT(cells, none), cR(cells, none), cD(cells, none), cC(cells, none), cW(cells, none), cA(cells, none), cS(cells, none), cG(cells, none), cHi(cells, none), cTx(cells, none), cTr(cells, none), cRc(cells, none), cPp(cells, none), cRm(cells, none);   // (cHi: the day's high of the apparent temperature, F, to set against his)
        std::vector<float> cRawCloud(cells, none), cRawDew(cells, none), cRawWind(cells, none), cRawGust(cells, none);   // the day's forecast values themselves (the blend's, daytime hours weighted): cloud %, dewpoint F, sustained wind mph, the day's highest gust mph (for the history of checks)
        std::vector<float> cN(cells, none);   // the place's normal high (degrees F), for the gross index's hot and cold lines
        // each hour's fields looked up once (not at every cell; and the rows below are shared out over the cores, which must not add to the grids)
        struct HourFields {
            int f;
            const std::vector<float> *a, *d, *c, *gust, *u, *p, *s, *y;
        };
        std::vector<HourFields> perHour;
        for (const int f : hours) {
            const std::string name = std::to_string(f);
            const auto optional = [&g] (const std::string& key) -> const std::vector<float> * {
                const auto found = g.find(key);
                return found != g.end() && !found->second.values.empty() ? &found->second.values : nullptr;
            };
            perHour.push_back({f, &g["a" + name].values, &g["d" + name].values, &g["c" + name].values, &g["g" + name].values, &g["u" + name].values, &g["p" + name].values, optional("s" + name), optional("y" + name)});
        }
        const std::vector<float> * txField = nullptr;
        const std::vector<float> * ppField = nullptr;
        if (const auto found = g.find("tx"); found != g.end() && !found->second.values.empty()) {
            txField = &found->second.values;
        }
        if (const auto found = g.find("pp"); found != g.end() && !found->second.values.empty()) {
            ppField = &found->second.values;
        }
        GfsGrid::forRows(shape.rows, cells, [&] (int fromRow, int toRow) {   // (each cell writes only its own place in the c* lists)
        for (int row = fromRow; row < toRow; row++) {
            const double lat = shape.lat0 - row * shape.step;
            for (int column = 0; column < shape.columns; column++) {
                const size_t at = static_cast<size_t>(row) * static_cast<size_t>(shape.columns) + static_cast<size_t>(column);
                double lon = shape.lon0 + column * shape.step;
                if (lon > 180.0) {
                    lon -= 360.0;
                }
                const double zone = lon / 15.0;   // hours of the sun's time ahead of UTC
                double normalHigh = std::numeric_limits<double>::quiet_NaN();   // the normal high of the day at the place (degrees F), where the climate adjustment has it
                double middle = 64.0;   // the middle of the comfortable range, degrees F (56.5 to 71.5): the weather of the day itself, whatever is normal for the place
                if (haveNcei) {
                    const double ncei = GfsNormals::shared().at(GfsNormals::Kind::High, normalDay, lon, lat);
                    if (std::isfinite(ncei)) {
                        normalHigh = ncei;
                        middle = std::max(64.0, normalHigh - 6.0);
                    }
                }
                if (std::isnan(normalHigh) && haveNormal) {
                    double meanK = normal.sample(lon < 0.0 ? lon + 360.0 : lon, lat);
                    if (!std::isnan(meanK)) {
                        meanK = meanK > 150.0 ? meanK - 273.15 : meanK;
                        normalHigh = meanK * 1.8 + 32.0 + 9.0 + normalOffsetAt(lon, lat);   // (his normals: ours + 9 and his offset at the place)
                        middle = std::max(64.0, normalHigh - 6.0);   // (the hours' range moves with the normal: at a 70 F normal high it is the fixed range)
                    }
                }
                const double nowLocal = runHours + zone;
                const double hourNow = nowLocal - 24.0 * std::floor(nowLocal / 24.0);
                const double target = std::floor(runHours / 24.0) + (day - 1);   // the day by the date of the run (UTC): the local daytime of that date
                (void) hourNow;
                double pHourMax = 0, wWorst = 1.0, tScore = 0, dScore = 0, cScore = 0, wScore = 0, pMax = 0, pSum = 0, smoke = 0, smokeWeight = 0, aSum = 0, high = -1000.0, gustMax = 0, rawCloud = 0, rawDew = 0, rawWind = 0, rawGust = 0;
                double count = 0;   // the weight of the hours (an hour counts fully from 10 to 18 o'clock and less towards 8 and 20, so that the cells where the hours fall differently do not make a line)
                for (const auto& hour : perHour) {
                    const int f = hour.f;
                    const double local = runHours + f + zone;
                    const double dayIndex = std::floor(local / 24.0), hourOfDay = local - 24.0 * dayIndex;
                    if (dayIndex != target || hourOfDay <= 8.0 || hourOfDay >= 20.0) {
                        continue;
                    }
                    const double weight = std::min({1.0, (hourOfDay - 8.0) / 2.0, (20.0 - hourOfDay) / 2.0});
                    double apparent = (*hour.a)[at], dewC = (*hour.d)[at];
                    // the blend's inputs on the scale his scores read them (his cloud cover is 11 points above the blend's, his wind 5 mph, his gusts 4 mph; fitted over 8,000 city days: correlations 0.86 to 0.92)
                    const double cloud = along(cloudToHis, (*hour.c)[at]), gust = along(gustToHis, (*hour.gust)[at] * 2.23694), sustained = along(windToHis, (*hour.u)[at] * 2.23694);
                    double rain = (*hour.p)[at];
                    {   // the fine particles (micrograms a cubic meter): the RRFS's (where it reaches) and GEOS-FP's (the dust, sea salt, black and organic carbon and sulfate), the larger where both have them
                        double fine = std::numeric_limits<double>::quiet_NaN();
                        if (hour.s != nullptr && !std::isnan((*hour.s)[at])) {
                            fine = (*hour.s)[at] * 1.0e9;
                        }
                        if (hour.y != nullptr && !std::isnan((*hour.y)[at])) {   // GEOS-FP's own PM2.5 (kg a cubic meter)
                            const double geos = (*hour.y)[at] * 1.0e9;
                            fine = std::isnan(fine) ? geos : std::max(fine, geos);
                        }
                        if (!std::isnan(fine)) {
                            smoke += weight * fine;
                            smokeWeight += weight;
                        }
                    }
                    apparent = apparent * 1.8 + 32.0;
                    const double dew = dewC * 1.8 + 32.0;
                    if (std::isnan(apparent) || std::isnan(dew) || std::isnan(cloud) || std::isnan(gust) || std::isnan(sustained) || std::isnan(rain)) {
                        continue;
                    }
                    const double outside = std::max(0.0, std::max(middle - 7.5 - apparent, apparent - (middle + 12.0)));   // degrees F outside the comfortable range (a warm day is fine to 76 F: his Tucson, 74 F, is Beautiful)
                    aSum += weight * apparent;
                    rawCloud += weight * (*hour.c)[at];
                    rawDew += weight * dew;
                    rawWind += weight * (*hour.u)[at] * 2.23694;
                    rawGust = std::max(rawGust, (*hour.gust)[at] * 2.23694);
                    if (weight >= 0.5) {
                        gustMax = std::max(gustMax, gust);
                    }
                    tScore += weight * (apparent >= 95.0 ? 0.0 : apparent < middle - 7.5 ? along(coldCurve, apparent + 4.0) : ramp(outside, 0.0, 14.0));   // (dangerous heat is never nice)
                    dScore += weight * along(dewCurve, dew);   // (a little under full marks for very dry air: about 92 at a 44 F dewpoint)
                    if (weight >= 0.5) {
                        high = std::max(high, apparent);
                    }
                    cScore += weight * along(skyCurve, cloud);   // (his sky: 5% cloud 98.9, 36% cloud 70.4; the power curve through both, nothing at an overcast)
                    const double windNow = along(sustainedCurve, sustained) * along(gustCurve, gust);
                    wScore += weight * windNow;
                    if (weight >= 0.5) {
                        wWorst = std::min(wWorst, windNow);   // (the windiest hour counts as much as the day's mean: a breezy afternoon is what people feel)
                    }   // (his Topeka, 12 mph, is Fair; a 7.8 mph day with 12.7 mph gusts scores 96.7: the sustained wind counts from 8 mph, nothing at 26)
                    pMax = std::max(pMax, weight * rain);
                    pHourMax = std::max(pHourMax, rain);
                    pSum += weight * rain;
                    count += weight;
                }
                if (count < 0.5) {
                    continue;
                }
                const double rain = std::min(100.0, 1.5 * pSum / count + 1.5);   // (his chance of rain is 1.5 times the blend's mean hourly chance of the daytime hours: correlation 0.93)
                // the temperature: half the hours' score (the range) and half the day's high (full marks from 70 F, 90 at 66 F, 70 at 62.6 F, nothing under 56 F; a loss over 80)
                const double rawHigh = high;
                const double highShift = middle - 64.0;   // (the day's high is judged by the same range, moved with it)
                high -= highShift;
                // (his day high against the normal: Dayton, 59 F with a 57 F normal, is 92 of 100; a high 12 F over the normal scores 70, 4 F over 90: 2.4 points a degree over, half that under)
                double txF = std::numeric_limits<double>::quiet_NaN();   // the blend's high of the day (F)
                if (txField != nullptr && !std::isnan((*txField)[at])) {
                    txF = (*txField)[at] * 1.8 + 32.0;
                }
                const double over = rawHigh - 1.5 - normalHigh;   // the day's high over the normal high (the apparent high less 1.5 F: the score is calibrated on it; the blend's TMAX, `tmax_day`, measures his high better but does not predict his score better)
                const double highScore = !std::isnan(normalHigh) ? (rawHigh < -500.0 || rawHigh >= 95.0 ? 0.0 : std::min({rawHigh - 5.5 < 56.5 ? along(coldCurve, rawHigh - 5.5) : 1.0, std::clamp(std::min(along(warmCurve, over), along(coldBelowCurve, over)) + along(normalFix, over) / 75.0, 0.0, 1.0)})) : high < -500.0 ? 0.0 : high >= 95.0 ? 0.0 : high > 80.0 ? 1.0 - 0.05 * (high - 80.0) : high >= 70.0 ? 1.0 : std::max(0.0, 1.0 - 0.0054 * (70.0 - high) * (70.0 - high));   // (our apparent high is 5.5 F over his apparent and 1.5 F over his 2 m high; his normals are in the offset map)
                cT[at] = static_cast<float>(0.25 * tScore / count + 0.75 * highScore);
                cD[at] = static_cast<float>(dScore / count);
                cC[at] = static_cast<float>(cScore / count);
                cW[at] = static_cast<float>(0.5 * wScore / count + 0.5 * wWorst);
                cR[at] = static_cast<float>(along(rainCurve, rain));
                cRc[at] = static_cast<float>(rain);
                cRm[at] = static_cast<float>(pHourMax);
                if (ppField != nullptr) {
                    cPp[at] = (*ppField)[at];
                }
                cHt[at] = static_cast<float>(along(heatCurve, rawHigh));   // (a moderate chance pulls the score down a good bit)
                cHi[at] = rawHigh < -500.0 ? none : static_cast<float>(rawHigh);
                cTx[at] = static_cast<float>(txF);
                cTr[at] = static_cast<float>(tScore / count);
                cA[at] = static_cast<float>(aSum / count);   // (the top levels are for a day that is warm in itself)
                cN[at] = static_cast<float>(normalHigh);
                cRawCloud[at] = static_cast<float>(rawCloud / count);
                cRawDew[at] = static_cast<float>(rawDew / count);
                cRawWind[at] = static_cast<float>(rawWind / count);
                cRawGust[at] = static_cast<float>(rawGust);
                cS[at] = static_cast<float>(smokeWeight >= 0.5 ? smoke / smokeWeight : 0.0);   // (no particles forecast, no cap)
                cG[at] = gustMax > 35.0 ? 1.0f : 0.0f;   // a gust over 35 mph at some hour: the share of the area around that has one is what caps
            }
        }
        });
        {   // the smoothing: the mean of the cells within 50 miles, the grids side by side on the cores (each on its own: the same values as one after another)
            const std::vector<std::vector<float> *> smoothed{&cT, &cR, &cD, &cC, &cW, &cA, &cS, &cG, &cHt, &cHi, &cTx, &cTr, &cRc, &cPp, &cRm, &cRawCloud, &cRawDew, &cRawWind, &cRawGust};
            std::atomic<size_t> next{0};
            const auto work = [&] {
                for (size_t k = next++; k < smoothed.size(); k = next++) {
                    smoothMiles(*smoothed[k], shape.rows, shape.columns, shape.lat0, shape.step);
                }
            };
            std::vector<std::thread> running;
            const size_t helpers = std::min<size_t>(smoothed.size(), std::max(1u, std::thread::hardware_concurrency())) - 1;
            for (size_t t = 0; t < helpers; t++) {
                running.emplace_back(work);
            }
            work();
            for (auto& thread : running) {
                thread.join();
            }
        }
        // AirNow's air quality (the reporting areas, the cities and their surroundings) for the day: the worst category within 50 miles caps a place (Good: nothing, but an index known to be over 35
        // is not for Perfect; Moderate: Beautiful; Unhealthy for Sensitive Groups: Fair; Unhealthy and worse: no level). Where the file has nothing for the day (the forecasts go about five days
        // out) there is no cap from it.
        std::vector<int> airCap(cells, 5);
        {
            const double midLocal = runHours - 6.3;   // the day's date by the sun's time at the middle of the country
            const double hourMid = midLocal - 24.0 * std::floor(midLocal / 24.0);
            const long dayCount = static_cast<long>(std::floor(runHours / 24.0)) + (day - 1);   // (the same day as the scores: the run's date plus the day less one)
            (void) midLocal;
            (void) hourMid;
            const auto points = AirNow::points(QDate{1970, 1, 1}.addDays(dayCount));
            const double radiusKm = 80.5;
            for (const auto& point : points) {
                // an hour's reading (it has an index) is not the day: it keeps a day from Perfect or Beautiful, no more (the user, 2026-11-17: "Pennsylvania feels like air quality": the Mon Valley's 172 at noon
                // blanked 311 Pennsylvania cities within 50 miles on day 1, where he says Fair); the forecast of the day (a category only) caps as it did
                const int cap = point.aqi >= 0.0 ? (point.aqi > 35.0 ? 4 : 5) : point.category >= 3 ? 0 : point.category == 2 ? 2 : point.category == 1 ? 4 : 5;
                if (cap >= 5) {
                    continue;
                }
                const int rowCenter = static_cast<int>(std::lround((shape.lat0 - point.lat) / shape.step));
                const int spanRows = static_cast<int>(radiusKm / (111.32 * shape.step)) + 1;
                for (int row = std::max(0, rowCenter - spanRows); row <= std::min(shape.rows - 1, rowCenter + spanRows); row++) {
                    const double lat = shape.lat0 - row * shape.step;
                    const double perDegree = 111.32 * std::max(0.2, std::cos(lat * pi / 180.0));
                    double lonCell = point.lon - shape.lon0;
                    while (lonCell < 0.0) lonCell += 360.0;
                    const int columnCenter = static_cast<int>(std::lround(lonCell / shape.step));
                    const int spanColumns = static_cast<int>(radiusKm / (perDegree * shape.step)) + 1;
                    for (int column = std::max(0, columnCenter - spanColumns); column <= std::min(shape.columns - 1, columnCenter + spanColumns); column++) {
                        const double dy = (lat - point.lat) * 111.32, dx = (shape.lon0 + column * shape.step - (point.lon < 0 && shape.lon0 >= 0 ? point.lon + 360.0 : point.lon)) * perDegree;
                        if (dx * dx + dy * dy <= radiusKm * radiusKm) {
                            auto& value = airCap[static_cast<size_t>(row) * static_cast<size_t>(shape.columns) + static_cast<size_t>(column)];
                            value = std::min(value, cap);
                        }
                    }
                }
            }
        }
        // the base each level needs (his day 1 colored 10% of the area Beautiful, 17% Nice, 63% Fair and 10% Decent: Fair is the wide band, Nice and Beautiful are the narrow ones; fitted with the temperature judged against the normal)
        GfsGrid::Grid gate = level, gateValue = level;   // what sets each cell's level, and its score (for the hover)
        std::array<GfsGrid::Grid, 8> parts{level, level, level, level, level, level, level, level};   // the ingredient scores and the weighted base (of 100) and the smoke, for the hover and for fitting the marks
        const double thP = 0.92, thB = 0.805, thN = 0.76, thF = 0.45, thD = 0.20;   // (his scale: Beautiful from about 82 of 100, as at Huntsville; the shares of his day 1: 10% Beautiful, 17% Nice, 60% Fair)
        GfsGrid::forPoints(cells, [&] (size_t fromCell, size_t toCell) {   // (each cell writes only its own place in the grids)
        for (size_t at = fromCell; at < toCell; at++) {
            double lonAt = shape.lon0 + static_cast<double>(at % static_cast<size_t>(shape.columns)) * shape.step;
            if (lonAt > 180.0) {
                lonAt -= 360.0;
            }
            if (std::isnan(cT[at]) || !insideUnitedStates(lonAt, shape.lat0 - static_cast<double>(at / static_cast<size_t>(shape.columns)) * shape.step)) {   // (a map of the land of the United States)
                level.values[at] = none;
                gate.values[at] = none;
                gateValue.values[at] = none;
                for (auto& part : parts) {
                    part.values[at] = none;
                }
                continue;
            }
            const double tScore = cT[at], rScore = rainScore(cRc[at]), dScore = cD[at], cScore = cC[at], wScore = cW[at], apparentMean = cA[at], smoke = cS[at], gusty = cG[at];
            // his score reads as 100 less a penalty for each ingredient, the temperature by far the heaviest (fitted to nine of his city scores: 90 points for a whole unit short on the temperature, 50 on the dewpoint,
            // 25 on the sky; rain and wind lighter, from his zone texts)
            const double heatScore = cHt[at];
            const double base = (0.35 * tScore + 0.25 * rScore + 0.06 * heatScore + 0.06 * dScore + 0.10 * cScore + 0.11 * wScore) / 0.93;
            // each ingredient allows a level up to the one its score reaches (the weakest of them rules: a level needs all of the ingredients at its mark, whatever the others are). The marks were
            // fitted to how the reference outlook's levels follow its ingredient scores (about 77% of 21,000 cities at the same level, against 69% for a cutoff on the weighted score)
            static const double marks[6][4] = {   // Decent, Fair, Nice, Beautiful (of 100): temperature, rain, heat, dewpoint, sky, wind
                {0, 18, 68, 91}, {0, 34, 89, 100}, {0, 50, 78, 100}, {17, 39, 67, 92}, {0, 25, 76, 89}, {0, 38, 75, 94}};   // (the wind mark of Beautiful 82 to 94, 2026-11-17, the user: "96 wind": his Beautiful cities have a wind score of 96 or more in three of four; the only mark that gained on both days, +0.3 on 17 Nov and +0.2 on 16 Nov, all of his cities, Beautiful 1,271 to 753, right 543 to 431 of his 2,040)   // (refitted on the blend's inputs on his scale, shares of the levels matched to his: 76% of his day 1 and 80% of his day 2 at the same level at 21,000 cities, 98% within one)
            const double scores[6] = {tScore * 100.0, rScore * 100.0, heatScore * 100.0, dScore * 100.0, cScore * 100.0, wScore * 100.0};
            // what sets the level, for the hover: the ingredient (0 temperature ... 5 wind) with the fewest marks reached, or the cap that took the level down last, or 10: nothing holds it back
            int value = 4;
            int weakest = 0;
            int weakestReached = 99;
            for (int ingredient = 0; ingredient < 6; ingredient++) {
                int reached = 0;
                for (int level = 0; level < 4; level++) {
                    reached += scores[ingredient] >= marks[ingredient][level] ? 1 : 0;
                }
                if (reached < weakestReached || (reached == weakestReached && scores[ingredient] < scores[weakest])) {
                    weakestReached = reached;
                    weakest = ingredient;
                }
                value = std::min(value, reached);
            }
            const int lowest = static_cast<int>(std::min_element(scores, scores + 6) - scores);   // the ingredient with the lowest score
            int gateCode = 10;
            double gateScore = std::numeric_limits<double>::quiet_NaN();
            if (value < 4) {
                gateCode = weakest;
                gateScore = scores[weakest];
            }
            if (value == 4) {
                if (base >= thP && scores[lowest] >= 96.0) {   // (Perfect: every ingredient all but flawless)
                    value = 5;
                } else {   // Beautiful, and the lowest ingredient is what keeps it from Perfect
                    gateCode = lowest;
                    gateScore = scores[lowest];
                }
            }
            const auto cap = [&] (int limit, int code) {
                if (limit < value) {
                    value = limit;
                    gateCode = code;
                    gateScore = std::numeric_limits<double>::quiet_NaN();
                }
            };
            cap(day <= 2 ? 5 : day == 3 ? 4 : 3, 6);   // the further the day, the lower the level the forecast can stand behind
            // the fine particles, the daytime mean (micrograms a cubic meter), by the EPA's air quality index: Perfect needs an index of 35 (8.4 micrograms), Beautiful about 55 (14), Nice 100 (35.4), Fair
            // 150 (55.4), and over that no level at all (Unhealthy)
            cap(smoke <= 8.4 ? 5 : smoke <= 14.0 ? 4 : smoke <= 35.4 ? 3 : smoke <= 55.4 ? 2 : 0, 7);
            cap(airCap[at], 8);
            // his files leave a day without a level where rain is likely (8 to 37% of his cities over 7 days, a mean chance of rain of 65%, a score but no category: a step under Decent): the day has
            // no level here when the chance of rain is 30% or over (the user, 2026-11-17: "30% or more should be blank or worse"; on the combined map blank is Meh, and the gross tiers are the worse).
            // On all of his cities, same level on days 1 to 7: 63.0 / 58.8 / 52.6 / 55.0 / 55.7 / 45.5 / 57.6% to 68.4 / 68.6 / 61.6 / 64.2 / 68.1 / 49.3 / 60.4% (20 to 25% is better on days 1 to 5, worse on 6)
            // and a cloudy day with a smaller chance (12% or over with a sky score of 40 or under) is blank too (the user, 2026-11-20: "still not enough meh (blank) days"; his blank share on days 1 to 3 is
            // 7 / 21 / 46%, ours with the 30% alone was 3 / 12 / 44%; fitted on his cities of 20 and 21 Nov: same blank-or-not on days 1 to 3 94.6 / 86.9 / 70.3% to about 95.5 / 88.6 / 75.5%)
            if (!std::isnan(cRc[at]) && (cRc[at] >= 30.0f || (cRc[at] >= 12.0f && cScore <= 0.40))) {
                cap(0, 1);
            }
            if (wScore < 0.2 || gusty >= 0.05) {   // gusts over 35 mph in the area around (or a mean gust past about 31 mph) hold a place at Decent whatever its score
                cap(1, 9);
            }
            for (size_t k = 0; k < 6; k++) {
                parts[k].values[at] = static_cast<float>(scores[k]);
            }
            parts[6].values[at] = static_cast<float>(base * 100.0);
            parts[7].values[at] = static_cast<float>(smoke);
            gate.values[at] = static_cast<float>(gateCode);
            gateValue.values[at] = static_cast<float>(gateScore);
            level.values[at] = static_cast<float>(value);
        }
        });
        {
            auto normalHighGrid = level;
            normalHighGrid.values.assign(cN.begin(), cN.end());
            g["normal_high"] = std::move(normalHighGrid);
            auto highGrid = level, meanGrid = level;
            highGrid.values.assign(cHi.begin(), cHi.end());
            meanGrid.values.assign(cA.begin(), cA.end());
            g["apparent_high"] = std::move(highGrid);
            auto tmaxGrid = level;
            tmaxGrid.values.assign(cTx.begin(), cTx.end());
            g["tmax_day"] = std::move(tmaxGrid);
            auto rangeGrid = level;
            rangeGrid.values.assign(cTr.begin(), cTr.end());
            g["t_range"] = std::move(rangeGrid);
            auto chanceGrid = level;
            chanceGrid.values.assign(cRc.begin(), cRc.end());
            g["rain_chance"] = std::move(chanceGrid);
            auto popGrid = level;
            popGrid.values.assign(cPp.begin(), cPp.end());
            g["pop12"] = std::move(popGrid);
            auto maxGrid = level;
            maxGrid.values.assign(cRm.begin(), cRm.end());
            g["rain_max"] = std::move(maxGrid);
            g["apparent_mean"] = std::move(meanGrid);
            for (const auto& [name, values] : {std::pair<const char *, const std::vector<float> *>{"raw_cloud", &cRawCloud}, {"raw_dew", &cRawDew}, {"raw_wind", &cRawWind}, {"raw_gust", &cRawGust}}) {
                auto raw = level;
                raw.values.assign(values->begin(), values->end());
                g[name] = std::move(raw);
            }
        }
        g["level"] = std::move(level);
        g["gate"] = std::move(gate);
        g["gatescore"] = std::move(gateValue);
        static const char * const partKeys[8] = {"s_temp", "s_rain", "s_heat", "s_dew", "s_sky", "s_wind", "s_base", "s_smoke"};
        for (size_t k = 0; k < 8; k++) {
            g[partKeys[k]] = std::move(parts[k]);
        }
    };
    // the smoke is the RRFS's (the blend has none): its near-surface fine particles at the same hours, as far as its runs reach (hour 84)
    x.extras.push_back({"RRFS", nbmWant("s", "MASSDEN", "8 m above ground", "", "aerosol=Total aerosol|aerosol_size <2.5e-06"), "RRFS smoke", 0, [sampleHours] (int hour) { return sampleHours(std::clamp(hour / 24, 1, 8)); }, 6});
    {   // GEOS-FP's fine particles at the same hours (the daytime of the days it has): the dust, sea salt, black carbon, organic matter and sulfate of its 3 hour surface averages
        // (the user, 2026-11-18: "RRFS for smoke to hour 84") the RRFS's smoke is used as far as it reaches and GEOS-FP's only beyond: the RRFS's main runs go to hour 84 and the run that is
        // taken may be up to 11 hours older than the blend's, so the blend's hours up to 72 are the RRFS's alone and the later ones have GEOS-FP's too (the larger of the two where both are there)
        const auto geosHours = [sampleHours] (int hour) {
            std::vector<int> later;
            for (const int f : sampleHours(std::clamp(hour / 24, 1, 8))) {
                if (f > 72) {
                    later.push_back(f);
                }
            }
            return later;
        };
        x.extras.push_back({"GEOS-FP", GfsData::Want{"y", "PM25", "aerosol", "", "", "", "-127,22,-65,52"}, "GEOS-FP particles", 0, geosHours, 0});
    }
    x.fill = [] (const Grids& g) { return pick(g, "level"); };
    x.hoverValues = {{"gate", "Limited by", {"Temperature", "Chance of rain", "Heat", "Dewpoint (humidity)", "Cloud cover (sky)", "Wind", "How far off the day is (a later day is held to a lower level)", "Smoke (fine particles)", "Air quality (AirNow)",
                                            "Gusts over 35 mph nearby", "Nothing: every ingredient allows the level"}},
                     {"gatescore", "Its score (of 100)", {}}, {"s_temp", "Temperature score (of 100)", {}}, {"s_rain", "Rain score (of 100)", {}}, {"s_heat", "Heat score (of 100)", {}}, {"s_dew", "Dewpoint score (of 100)", {}},
                     {"s_sky", "Sky score (of 100)", {}}, {"s_wind", "Wind score (of 100)", {}}, {"s_base", "Weighted base (of 100)", {}}, {"s_smoke", "Smoke (micrograms a cubic meter)", {}}, {"normal_high", "Normal high of the place (F)", {}}, {"apparent_high", "Day's high, feels like (F)", {}}, {"apparent_mean", "Daytime mean, feels like (F)", {}}, {"tmax_day", "Day's high from the blend (F)", {}}, {"t_range", "Temperature score of the hours (of 1)", {}}, {"rain_chance", "Chance of rain of the day, his scale (%)", {}}, {"pop12", "12 hour chance of precipitation of the day, the blend's (%)", {}}, {"rain_max", "Highest chance of the daytime hours (%)", {}},
                     {"raw_cloud", "Cloud cover, daytime mean, the blend's (%)", {}}, {"raw_dew", "Dewpoint, daytime mean (F)", {}}, {"raw_wind", "Sustained wind, daytime mean (mph)", {}}, {"raw_gust", "Highest gust of the daytime hours (mph)", {}}};
    x.ramp = Ramp{{{1.0, QColor{"#d6e7a3"}}, {2.0, QColor{"#9fd486"}}, {3.0, QColor{"#4fb868"}}, {4.0, QColor{"#1a8c9a"}}, {5.0, QColor{"#f5b800"}}}, true};   // each level starts at its whole number; the scale ends at 5
    x.fillTitle = "Nice weather in the daytime: 0 none (rain likely), 1 Decent, 2 Fair, 3 Nice, 4 Beautiful, Perfect 5/5";
    x.legendStep = 1;
    p.push_back(x);
    // ---- the Gross to Miserable index (the user's specification, 2026-11-16): the nice outlook turned over, a score of the day's discomfort from 0 up, in four tiers (1 Mild, 2 Gross from
    // 20, 3 Nasty from 45, 4 Miserable from 70). Each daytime hour (8 to 20 by the sun, the hours the nice outlook reads) is scored and the day takes its worst hour:
    //   feels like (the blend's apparent temperature): 1.5 a degree F over 85 or under 45; dewpoint: 2.5 a degree over 65; precipitation likely (the hour's chance 50% or more): 15, or 40 when
    //   freezing rain or sleet is the likely type (PTYPE's chances); chilly dampness (under 50 F with RH over 85%): 15; sustained wind: 1.2 a mph over 15; feels like 105 F or more, or -10 or
    //   less: 50. The day: the smoke's daytime mean over 55.4 micrograms (AQI over 150): 35. (Severe weather warnings are the spec's too, but a forecast day has none: left out.)
    // Two charts: the index alone (Mild left clear) and the two outlooks in one map where a place is either a nice level or a gross tier, never both (a Gross day or worse shows its tier).
    // The colors keep clear of the nice ones (greens, teal, and Perfect's gold): Gross peach, Nasty orange-red, Miserable deep red (the spec's yellow would sit beside Perfect's gold).
    {
        const auto niceNeeds = x.needs;
        const auto niceDerive = x.derive;
        // the 6 hour rain amounts that can fall in a cell's day (local 6 o'clock to 6 o'clock, whatever the run's hour and the cell's longitude): the day's rain, against what is a big day for the place
        const auto rainHours = [] (int day) {
            std::vector<int> hours;
            for (int f = std::max(6, 24 * (day - 1) - 6); f <= 24 * (day - 1) + 36; f += 6) {
                hours.push_back(f);
            }
            return hours;
        };
        const auto grossNeeds = [niceNeeds, sampleHours, rainHours, lastDay, nbmWant, atHour, window] (int hour) {
            auto needs = niceNeeds(hour);
            for (const int f : rainHours(std::clamp(hour / 24, 1, lastDay))) {   // the blend's amounts (millimeters): to 36 hours the hours (every run has them; the 6 hour amounts are only in the main runs), then 6 hours at a time
                if (f <= 36) {
                    for (int h = f - 5; h <= f; h++) {
                        needs.push_back({h, nbmWant("q" + std::to_string(h), "APCP", "surface", window(h, 1, "acc"))});
                    }
                } else {
                    needs.push_back({f, nbmWant("Q" + std::to_string(f), "APCP", "surface", window(f, 6, "acc"))});
                }
            }
            for (const int f : sampleHours(std::clamp(hour / 24, 1, lastDay))) {
                const std::string at = std::to_string(f);
                needs.push_back({f, nbmWant("zr" + at, "PTYPE", "surface", atHour(f), "prob >=3 <4")});   // freezing rain, if it falls
                needs.push_back({f, nbmWant("ip" + at, "PTYPE", "surface", atHour(f), "prob >=8 <9")});   // ice pellets (sleet), if it falls
            }
            return needs;
        };
        const auto grossDerive = [niceDerive, sampleHours, rainHours, lastDay, smoothMiles] (Grids& g, const Context& context) {
            niceDerive(g, context);   // the nice levels (and the map's mask: NaN off the land of the United States), the daytime smoke
            if (!g.count("level")) {
                return;
            }
            const auto& level = g.at("level");
            const int day = std::clamp(context.hour / 24, 1, lastDay);
            const QDate runDate = QDate::fromString(QString::fromStdString(context.run.date), "yyyyMMdd");
            const double runHours = QDate{1970, 1, 1}.daysTo(runDate) * 24.0 + std::atoi(context.run.cycle.c_str());
            const double target = std::floor(runHours / 24.0) + (day - 1);   // (the day as the nice outlook takes it)
            const auto hours = sampleHours(day);
            // The score is smoothed over 50 miles like the nice ingredients, but the hard dangers are checked afterwards on each cell (the user, 2026-11-20: "the hard dangerous get checked afterwards, but 50 mile
            // smooth"): the day's worst hour without the extremes' 50 points is what is smoothed; where an hour had a feels like of 105 F or more or -10 F or less, the cell takes the smoothed score plus 50, or its
            // own unsmoothed score if that is more, so that a real danger is not averaged away; the smoke's 35 points go on after, from the particles already smoothed.
            auto score = level;
            std::vector<float> danger(level.values.size(), std::nanf(""));   // the unsmoothed score (the extremes in) of the cells that had a dangerous hour
            // each hour's grids looked up once (not by name at every point), the rows on every core
            const auto gridOf = [&g] (const std::string& key) -> const std::vector<float> * { const auto found = g.find(key); return found == g.end() || found->second.values.empty() ? nullptr : &found->second.values; };
            struct HourGrids {
                int f;
                const std::vector<float> * a, * d, * u, * p, * zr, * ip;
            };
            std::vector<HourGrids> hourGrids;
            for (const int f : hours) {
                const std::string n = std::to_string(f);
                hourGrids.push_back({f, gridOf("a" + n), gridOf("d" + n), gridOf("u" + n), gridOf("p" + n), gridOf("zr" + n), gridOf("ip" + n)});
            }
            const auto normalFound = g.find("normal_high");
            const std::vector<float> * normals = normalFound == g.end() ? nullptr : &normalFound->second.values;
            GfsGrid::forRows(level.rows, level.values.size(), [&] (int fromRow, int toRow) {
            for (int row = fromRow; row < toRow; row++) {
                for (int column = 0; column < level.columns; column++) {
                    const size_t at = static_cast<size_t>(row) * static_cast<size_t>(level.columns) + static_cast<size_t>(column);
                    if (std::isnan(level.values[at])) {
                        score.values[at] = std::nanf("");
                        continue;
                    }
                    double lon = level.lon0 + column * level.step;
                    if (lon > 180.0) {
                        lon -= 360.0;
                    }
                    const double zone = lon / 15.0;
                    // the hot and cold lines moved half as far as the place's normal high is from 70 F (a little of the normal: the user, 2026-11-16); feels like over 100 is
                    // always hot, whatever is normal (the hot line never above 100)
                    const double normal = normals ? static_cast<double>((*normals)[at]) : std::nan("");
                    double coldLine = 45.0, hotLine = 85.0;
                    GrossScore::lines(normal, coldLine, hotLine);
                    double worst = -1.0, worstDanger = -1.0;
                    bool dangerous = false;
                    for (const auto& hg : hourGrids) {
                        const double local = runHours + hg.f + zone;
                        const double dayIndex = std::floor(local / 24.0), hourOfDay = local - 24.0 * dayIndex;
                        if (dayIndex != target || hourOfDay < 9.0 || hourOfDay > 19.0) {
                            continue;
                        }
                        const auto value = [at] (const std::vector<float> * grid) { return grid ? static_cast<double>((*grid)[at]) : std::nan(""); };
                        const double feels = value(hg.a) * 1.8 + 32.0, dew = value(hg.d) * 1.8 + 32.0;
                        const double wind = value(hg.u) * 2.23694, chance = value(hg.p);
                        const double temp = GrossScore::temperatureFrom(feels, wind), rh = GrossScore::humidityFrom(temp, dew);   // (not fetched: see GrossScore.h)
                        const double icy = (std::isnan(value(hg.zr)) ? 0.0 : value(hg.zr)) + (std::isnan(value(hg.ip)) ? 0.0 : value(hg.ip));
                        if (std::isnan(feels) || std::isnan(dew)) {
                            continue;
                        }
                        GrossScore::Hour hour;
                        hour.feels = feels;
                        hour.dew = dew;
                        hour.temp = temp;
                        hour.humidity = rh;
                        hour.wind = wind;
                        hour.rainChance = chance;
                        hour.icyChance = icy;
                        worst = std::max(worst, GrossScore::score(hour, coldLine, hotLine, false));
                        if (GrossScore::extreme(hour)) {
                            dangerous = true;
                            worstDanger = std::max(worstDanger, GrossScore::score(hour, coldLine, hotLine));
                        }
                    }
                    if (worst < 0.0) {
                        score.values[at] = std::nanf("");
                        continue;
                    }
                    score.values[at] = static_cast<float>(worst);
                    if (dangerous) {
                        danger[at] = static_cast<float>(worstDanger);
                    }
                }
            }
            });
            smoothMiles(score.values, score.rows, score.columns, score.lat0, score.step);
            // Rain over what the place knows (the user, 2026-12-01, the flooding in California: "a certain amount of rain over climate should be miserable+", "percentile rain, 95+"): the day's forecast rain
            // (the blend's 6 hour amounts from local 6 o'clock to 6 o'clock) at or over the 95th percentile of the wet days of the month there (GfsRainClimate, CPC gauges 1991-2020) is Miserable, at or over
            // the 99th worse. Not smoothed over 50 miles, like the hard dangers; and under half an inch it is never one (a dry place's big day can be a few millimeters).
            std::vector<float> rainDay(score.values.size(), std::nanf("")), rainBig(score.values.size(), std::nanf(""));
            {
                const QDate runDate = QDate::fromString(QString::fromStdString(context.run.date), "yyyyMMdd");
                const double runHours = QDate{1970, 1, 1}.daysTo(runDate) * 24.0 + std::atoi(context.run.cycle.c_str());
                const double target = std::floor(runHours / 24.0) + (day - 1);
                const int month = QDate{1970, 1, 1}.addDays(static_cast<int>(target)).month();
                const auto rainFields = rainHours(day);
                const auto& climate = GfsRainClimate::shared();
                // each window's grids looked up once: the 1 hour amounts to 36 hours, then the 6 hour ones (an empty list where one is not there: that window does not count)
                std::vector<std::pair<int, std::vector<const std::vector<float> *>>> windows;
                for (const int f : rainFields) {
                    std::vector<const std::vector<float> *> parts;
                    for (int h = (f <= 36 ? f - 5 : f); h <= f; h++) {
                        const auto found = g.find((f <= 36 ? "q" : "Q") + std::to_string(h));
                        parts.push_back(found == g.end() ? nullptr : &found->second.values);
                    }
                    windows.emplace_back(f, std::move(parts));
                }
                GfsGrid::forRows(score.rows, score.values.size(), [&] (int fromRow, int toRow) {
                for (int row = fromRow; row < toRow; row++) {
                    for (int column = 0; column < score.columns; column++) {
                        const size_t at = static_cast<size_t>(row) * static_cast<size_t>(score.columns) + static_cast<size_t>(column);
                        if (std::isnan(score.values[at])) {
                            continue;
                        }
                        double lon = score.lon0 + column * score.step;
                        if (lon > 180.0) {
                            lon -= 360.0;
                        }
                        const double zone = lon / 15.0;
                        double total = 0.0;
                        int found = 0;
                        const auto amount = [at] (const std::vector<float> * grid) {   // millimeters; NaN where the field is not there
                            return grid == nullptr || grid->size() <= at ? std::nan("") : static_cast<double>((*grid)[at]);
                        };
                        for (const auto& [f, parts] : windows) {
                            const double local = runHours + f + zone;
                            if (local <= 24.0 * target + 6.0 || local > 24.0 * target + 30.0) {
                                continue;
                            }
                            double sum = 0.0;
                            bool whole = true;   // a window counts when all of it is there
                            if (f <= 36) {
                                for (const auto * part : parts) {
                                    const double v = amount(part);
                                    std::isnan(v) ? whole = false : sum += std::max(v, 0.0);
                                }
                            } else {
                                const double v = amount(parts.front());
                                std::isnan(v) ? whole = false : sum = std::max(v, 0.0);
                            }
                            if (whole) {
                                total += sum;
                                found++;
                            }
                        }
                        if (found == 0) {
                            continue;
                        }
                        rainDay[at] = static_cast<float>(total / 25.4);
                        const double lat = score.lat0 - row * score.step;
                        const double p95 = climate.mm(month, GfsRainClimate::Percentile::P95, lon, lat), p99 = climate.mm(month, GfsRainClimate::Percentile::P99, lon, lat);
                        rainBig[at] = std::isnan(p95) ? std::nanf("") : static_cast<float>(p95 / 25.4);
                        if (total >= 12.7 && !std::isnan(p95) && total >= p95) {
                            score.values[at] = std::max(score.values[at], !std::isnan(p99) && total >= p99 ? 90.0f : 70.0f);
                        }
                    }
                }
                });
            }
            const auto& field_s_smoke = valuesOf(g, "s_smoke");   // (looked up once, not at every point)
            for (size_t i = 0; i < score.values.size(); i++) {
                if (std::isnan(score.values[i])) {
                    continue;
                }
                if (!std::isnan(danger[i])) {
                    score.values[i] = std::max(score.values[i] + 50.0f, danger[i]);
                }
                if (i < field_s_smoke.size() && field_s_smoke[i] > 55.4f) {   // AQI over 150
                    score.values[i] += 35.0f;
                }
            }
            auto tier = score, both = score, named = score;
            for (size_t i = 0; i < score.values.size(); i++) {
                const float v = score.values[i];
                if (std::isnan(v) || std::isnan(level.values[i])) {
                    tier.values[i] = both.values[i] = named.values[i] = std::nanf("");
                    continue;
                }
                const int t = GrossScore::tier(v);
                tier.values[i] = t >= 2 ? -static_cast<float>(t - 1) : 0.0f;   // Gross -1, Nasty -2, Miserable -3; Mild 0 (the user, 2026-11-17: the gross side as negatives)
                // 6 Gross, 7 Nasty, 8 Miserable; else the nice level (0 none, 1 Decent, 2 Fair to 5 Perfect). One day, the nice outlook with the rules of the gross side in it: a place is either a nice level or a
                // gross tier, never both (the user, 2026-11-18: "combine the nice and gross day", Decent shown as the nice page has it; before, a Decent day that was not gross was left blank as "meh")
                named.values[i] = t >= 2 ? static_cast<float>(4 + t) : level.values[i];   // for the name in the hover (0 to 8)
                both.values[i] = t >= 2 ? -static_cast<float>(t - 1) : level.values[i];   // the one scale: -3 Miserable, -2 Nasty, -1 Gross, 0 none (clear), 1 Decent, 2 Fair to 5 Perfect
            }
            for (auto& v : score.values) {
                v = -v;   // the discomfort as a negative number, 0 down: the other side of the nice levels
            }
            auto rainGrid = level, bigGrid = level;
            rainGrid.values = std::move(rainDay);
            bigGrid.values = std::move(rainBig);
            g["rain_day"] = std::move(rainGrid);
            g["rain_p95"] = std::move(bigGrid);
            g["gross"] = std::move(score);
            g["nice_gross_name"] = std::move(named);
            g["gross_tier"] = std::move(tier);
            g["nice_gross"] = std::move(both);
        };
        static const QColor gross{"#f3c6a5"}, nasty{"#e8603c"}, miserable{"#a8141c"};
        {
            auto gx = x;
            gx.id = "gross_weather";
            gx.label = "Gross to Miserable Weather Outlook (hour 24 = day 1)";
            gx.needs = grossNeeds;
            gx.derive = grossDerive;
            gx.fill = [] (const Grids& g) { return pick(g, "gross_tier"); };
            gx.ramp = Ramp{{{-3.0, miserable}, {-2.0, nasty}, {-1.0, gross}, {0.0, QColor{0, 0, 0, 0}}}, true};   // (0, Mild: clear; a block for each stop)
            gx.fillTitle = "Gross to Miserable in the daytime: -1 Gross, -2 Nasty, -3 Miserable (0 Mild: clear)";
            gx.hoverValues = {{"gross", "Gross score, negative (the day's worst hour)", {}}, {"rain_day", "Rain forecast for the day (in)", {}}, {"rain_p95", "A big rain day here and now, 95th percentile (in)", {}}};
            gx.legendStep = 1;
            p.push_back(gx);
        }
        {
            auto cx = x;
            cx.id = "nice_gross_weather";
            cx.label = "Nice and Gross Weather Outlook (hour 24 = day 1)";
            cx.needs = grossNeeds;
            cx.derive = grossDerive;
            cx.fill = [] (const Grids& g) { return pick(g, "nice_gross"); };
            cx.ramp = Ramp{{{-3.0, miserable}, {-2.0, nasty}, {-1.0, gross}, {0.0, QColor{0, 0, 0, 0}}, {1.0, QColor{"#d6e7a3"}}, {2.0, QColor{"#9fd486"}}, {3.0, QColor{"#4fb868"}}, {4.0, QColor{"#1a8c9a"}},
                                {5.0, QColor{"#f5b800"}}}, true};   // (0, no level: clear; the nice levels as the nice outlook has them)
            cx.fillTitle = "Nice weather in the daytime: 1 Decent, 2 Fair, 3 Nice, 4 Beautiful, 5 Perfect; the gross side: -1 Gross, -2 Nasty, -3 Miserable; blank: none (rain likely)";
            cx.hoverValues.push_back({"nice_gross_name", "Day", {"None (rain likely)", "Decent", "Fair", "Nice", "Beautiful", "Perfect", "Gross", "Nasty", "Miserable"}});
            cx.hoverValues.push_back({"level", "Nice level (without the gross side)", {"None", "Decent", "Fair", "Nice", "Beautiful", "Perfect"}});
            cx.hoverValues.push_back({"gross", "Gross score, negative (the day's worst hour)", {}});
            cx.hoverValues.push_back({"rain_day", "Rain forecast for the day (in)", {}});
            cx.hoverValues.push_back({"rain_p95", "A big rain day here and now, 95th percentile (in)", {}});
            cx.legendStep = 1;
            p.push_back(cx);
        }
    }
}
// ---- the RTMA and URMA surface analyses (2.5 km, the hour of the analysis only): the blend's surface charts made from the analysis's own fields
for (const char * source : {"RTMA", "URMA", "RTMA-RU", "RTMA-AK", "URMA-AK", "RTMA-HI", "URMA-HI", "RTMA-PR", "URMA-PR", "RTMA-GU"}) {
    const auto analysisChart = [&, source] (const char * id, const char * label, const char * variable, const char * level, const Ramp& ramp, const char * title, Quantity quantity, double step, bool barbs) {
        Product x;
        x.source = source;
        x.id = id;
        x.label = label;
        x.needs = [=] (int hour) {
            std::vector<GfsData::Need> needs{{hour, nbmWant("f", variable, level, "anl")}};
            if (barbs) {
                needs.push_back({hour, nbmWant("ws", "WIND", "10 m above ground", "anl")});
                needs.push_back({hour, nbmWant("wd", "WDIR", "10 m above ground", "anl")});
            }
            return needs;
        };
        if (barbs) {
            x.derive = windComponents;
            x.barbU = "u";
            x.barbV = "v";
        }
        x.fill = [] (const Grids& g) { return pick(g, "f"); };
        x.ramp = ramp;
        x.fillTitle = title;
        x.quantity = quantity;
        x.legendStep = step;
        return x;
    };
    p.push_back(analysisChart("2m_temp_10m_wnd", "2 m Temperature and 10 m Wind", "TMP", "2 m above ground", bands4F(temperature(), -32, 112), "2 m temperature", Quantity::Temperature, 5, true));
    p.push_back(analysisChart("2m_dewp_10m_wnd", "2 m Dewpoint and 10 m Wind", "DPT", "2 m above ground", bands4F(dewpoint(), -40, 84), "2 m dewpoint", Quantity::Temperature, 5, true));
    p.push_back(analysisChart("total_cloud_cover", "Total Cloud Cover and 10 m Wind", "TCDC", "entire atmosphere (considered as a single layer)", cloudCover(), "Total cloud cover (%)", Quantity::Other, 10, true));
    {   // the gust is the fill; the barbs are the sustained wind
        auto x = analysisChart("10m_wnd_gust", "10 m Wind and Gust", "GUST", "10 m above ground", lowWind(), "10 m wind gust (kt)", Quantity::Other, 10, true);
        x.fill = [] (const Grids& g) { return GfsGrid::scaled(pick(g, "f"), msToKnots); };
        p.push_back(x);
    }
    {
        auto x = analysisChart("visibility", "2-meter Visibility", "VIS", "surface", visibilityRamp(), "Visibility (miles)", Quantity::Other, 0, false);
        x.fill = [] (const Grids& g) { return GfsGrid::scaled(pick(g, "f"), 1.0 / 1609.344); };
        x.palette = "vis";
        p.push_back(x);
    }
    {   // the analysed ceiling (CEIL, meters; every one of these analyses has it)
        auto x = analysisChart("ceiling", "Cloud Ceiling", "CEIL", "cloud ceiling", ceilingRamp(), "Ceiling (feet)", Quantity::Other, 0, false);
        x.fill = [] (const Grids& g) {   // (feet; the analyses write "no ceiling" as 52,493 ft: left clear, so the low ceilings stand out)
            auto out = GfsGrid::scaled(pick(g, "f"), 3.28084);
            for (auto& v : out.values) {
                v = v < 40000.0f ? v : std::nanf("");
            }
            return out;
        };
        x.palette = "ceiling";
        x.fillTitle = "Ceiling (feet; none: clear)";
        p.push_back(x);
    }
}
{   // the temperature extreme of the 12 hours that end at this hour (the blend has them only for the periods it makes: 12 hour minimum and maximum)
    for (const auto& [id, label, variable, kind] : {std::tuple{"2m_min_temp", "2 m Minimum Temperature (12 hours ending)", "TMIN", "min"}, {"2m_max_temp", "2 m Maximum Temperature (12 hours ending)", "TMAX", "max"}}) {
        Product x;
        x.source = "NBM";
        x.id = id;
        x.label = label;
        x.needs = [=] (int hour) { return std::vector<GfsData::Need>{{hour, nbmWant("f", variable, "2 m above ground", window(hour, 12, kind))}}; };
        x.fill = [] (const Grids& g) { return pick(g, "f"); };
        x.ramp = temperature();
        x.fillTitle = "2 m temperature extreme";
        x.quantity = Quantity::Temperature;
        x.legendStep = 5;
        p.push_back(x);
    }
}
// precipitation and snowfall of the 1, 6 and 12 hours that end at the hour; the whole total is the sum of the 6 hour pieces
const auto nbmAccum = [&] (const char * id, const char * label, const char * variable, int length, const Ramp& ramp, Quantity quantity, double scale) {
    Product x;
    x.source = "NBM";
    x.id = id;
    x.label = label;
    x.needs = [=] (int hour) {
        std::vector<GfsData::Need> needs;
        if (length > 0) {
            needs.push_back({hour, nbmWant("a0", variable, "surface", window(hour, length, "acc"))});
        } else {   // the sum of the 6 hour pieces from the start to this hour
            int n = 0;
            for (int end = hour; end > 0; end -= 6) {
                needs.push_back({end, nbmWant("a" + std::to_string(n++), variable, "surface", window(end, std::min(6, end), "acc"))});
            }
        }
        return needs;
    };
    if (length != 1) {   // the 1 hour amounts of the same run added up: for the hours the 6 and 12 hour amounts are not made, as long as the hourly files go (the first 36 hours)
        x.fallbackNeeds = [=] (int hour) {
            std::vector<GfsData::Need> needs;
            const int count = length > 0 ? length : hour;
            if (hour > 36 || hour - count < 0) {
                return needs;
            }
            for (int i = 0; i < count; i++) {
                needs.push_back({hour - i, nbmWant("a" + std::to_string(i), variable, "surface", window(hour - i, 1, "acc"))});
            }
            return needs;
        };
    }
    x.derive = [scale] (Grids& g, const Context&) {
        auto sum = g["a0"];
        for (const auto& [key, grid] : g) {
            if (key != "a0" && key.size() >= 2 && key[0] == 'a' && std::isdigit(static_cast<unsigned char>(key[1]))) {
                for (size_t i = 0; i < sum.values.size(); i++) {
                    sum.values[i] += grid.values[i];
                }
            }
        }
        for (auto& v : sum.values) {
            v = static_cast<float>(std::max(0.0f, v) * scale);
        }
        g["sum"] = std::move(sum);
    };
    x.fill = [] (const Grids& g) { return pick(g, "sum"); };
    x.ramp = ramp;
    x.quantity = quantity;
    x.fillTitleFor = [length, label] (int hour) {
        return length > 0 ? std::string{label} + ", the " + std::to_string(length) + " hours ending at hour " + std::to_string(hour) : std::string{label} + ", from the start to hour " + std::to_string(hour);
    };
    x.legendStep = 0.0;
    return x;
};
p.push_back(nbmAccum("precip_p01", "Total Precipitation", "APCP", 1, precipitation(), Quantity::Millimeters, 1.0));
p.push_back(nbmAccum("precip_p06", "Total Precipitation", "APCP", 6, precipitation(), Quantity::Millimeters, 1.0));
p.push_back(nbmAccum("precip_p12", "Total Precipitation", "APCP", 12, precipitation(), Quantity::Millimeters, 1.0));
p.push_back(nbmAccum("precip_ptot", "Accumulated Precipitation", "APCP", 0, precipitation(), Quantity::Millimeters, 1.0));
p.push_back(nbmAccum("snow_p06", "Snowfall", "ASNOW", 6, snowfall(), Quantity::Centimeters, 100.0));   // the grid is in meters
p.push_back(nbmAccum("snow_p12", "Snowfall", "ASNOW", 12, snowfall(), Quantity::Centimeters, 100.0));
p.push_back(nbmAccum("snow_ptot", "Accumulated Snowfall", "ASNOW", 0, snowfall(), Quantity::Centimeters, 100.0));
{   // the chance of thunder in the 6 hours that end at this hour, and the CAPE
    Product x;
    x.source = "NBM";
    x.id = "tstm_prob";
    x.label = "Thunderstorm Probability (6 hours ending)";
    x.needs = [=] (int hour) { return std::vector<GfsData::Need>{{hour, nbmWant("f", "TSTM", "surface", window(hour, 6, "acc"), "probability forecast")}}; };
    x.fill = [] (const Grids& g) { return pick(g, "f"); };
    x.ramp = probability();
        x.palette = "prob";
    x.fillTitle = "Chance of a thunderstorm (%)";
    x.legendStep = 10;
    p.push_back(x);
    Product y;
    y.source = "NBM";
    y.id = "cape";
    y.label = "Surface-Based CAPE";
    y.needs = [=] (int hour) { return std::vector<GfsData::Need>{{hour, nbmWant("f", "CAPE", "surface", atHour(hour))}}; };
    y.fill = [] (const Grids& g) { return pick(g, "f"); };
    y.ramp = capeRamp();
    y.fillTitle = "Surface-based CAPE (J/kg)";
    y.legendStep = 500;
    p.push_back(y);
}

// ---- the rest of the blend's maps: chances of precipitation and of each type, snow (hourly, the percentiles, the chance of reaching an amount), the snow to liquid ratio, thunderstorm
// coverage and chance, visibility, ceiling and echo top, and the chances of low visibility and low ceilings
{
    const auto nbmChart = [&] (const char * id, const char * label) {
        Product x;
        x.source = "NBM";
        x.id = id;
        x.label = label;
        return x;
    };
    const auto chance = [&] (const char * id, const char * label, const char * variable, const char * level, std::function<std::string(int)> forecast, const char * detail, const char * title) {
        auto x = nbmChart(id, label);
        const std::string var = variable, lev = level, det = detail;
        x.needs = [=] (int hour) { return std::vector<GfsData::Need>{{hour, nbmWant("f", var.c_str(), lev.c_str(), forecast(hour), det)}}; };
        x.fill = [] (const Grids& g) { return pick(g, "f"); };
        x.ramp = probability();
        x.palette = "prob";
        x.fillTitle = title;
        x.legendStep = 10;
        return x;
    };
    const auto accWindow = [window] (int length) { return [window, length] (int hour) { return window(hour, std::min(length, hour), "acc"); }; };
    p.push_back(chance("1hour_precip_chance", "1-hour Chance of Precipitation", "APCP", "surface", accWindow(1), "prob >0.254", "Chance of 0.01 in or more of precipitation in the hour (%)"));
    p.push_back(chance("6hour_precip_chance", "6-hour Chance of Precipitation", "APCP", "surface", accWindow(6), "prob >0.254", "Chance of 0.01 in or more of precipitation in 6 hours (%)"));
    p.push_back(chance("12hour_precip_chance", "12-hour Chance of Precipitation", "APCP", "surface", accWindow(12), "prob >0.254", "Chance of 0.01 in or more of precipitation in 12 hours (%)"));
    const auto now = [atHour] (int hour) { return atHour(hour); };
    // (the types are GRIB2's table 4.201: 1 rain, 3 freezing rain, 5 snow, 6 wet snow, 8 ice pellets)
    p.push_back(chance("prob_rain", "Probability of Rain", "PTYPE", "surface", now, "prob >=1 <2", "Chance of rain (%)"));
    p.push_back(chance("prob_snow", "Probability of Snow", "PTYPE", "surface", now, "prob >=5 <7", "Chance of snow (%)"));
    p.push_back(chance("prob_sleet", "Probability of Sleet", "PTYPE", "surface", now, "prob >=8 <9", "Chance of sleet (%)"));
    p.push_back(chance("prob_freezing_rain", "Probability of Freezing Rain", "PTYPE", "surface", now, "prob >=3 <4", "Chance of freezing rain (%)"));
    for (const auto& [id, label, inches, meters] : {std::tuple{"prob_1h_snow_0.1in", "Probability of 1-hour 0.1 inch of snow", "0.1 in", "0.00254"}, {"prob_1h_snow_0.5in", "Probability of 1-hour 0.5 inch of snow", "0.5 in", "0.0127"},
                                                    {"prob_1h_snow_1in", "Probability of 1-hour 1 inch of snow", "1 in", "0.0254"}, {"prob_1h_snow_1.5in", "Probability of 1-hour 1.5 inch of snow", "1.5 in", "0.0381"},
                                                    {"prob_1h_snow_2in", "Probability of 1-hour 2 inches of snow", "2 in", "0.0508"}, {"prob_1h_snow_3in", "Probability of 1-hour 3 inches of snow", "3 in", "0.0762"},
                                                    {"prob_1h_snow_4in", "Probability of 1-hour 4 inches of snow", "4 in", "0.1016"}}) {
        p.push_back(chance(id, label, "ASNOW", "surface", accWindow(1), (std::string{"prob >"} + meters).c_str(), (std::string{"Chance of "} + inches + " or more of snow in the hour (%)").c_str()));
    }
    p.push_back(nbmAccum("1hour_accu_snow", "1-hour accumulated snow", "ASNOW", 1, snowfall(), Quantity::Centimeters, 100.0));
    for (const int level : {10, 50, 90}) {   // the amounts that 10, 50 and 90 per cent of the blend's members stay under
        auto x = nbmChart((std::to_string(level) + "th_percentile_1hr_snow").c_str(), (std::to_string(level) + "th Percentile Hourly Snowfall").c_str());
        const auto detail = std::to_string(level) + "% level";
        x.needs = [=] (int hour) { return std::vector<GfsData::Need>{{hour, nbmWant("f", "ASNOW", "surface", std::to_string(hour - 1) + "-" + std::to_string(hour) + " hour acc@*", detail)}}; };
        x.fill = [] (const Grids& g) { return GfsGrid::scaled(pick(g, "f"), 100.0); };
        x.ramp = snowfall();
        x.quantity = Quantity::Centimeters;
        x.fillTitle = std::to_string(level) + "th percentile of the snow in the hour";
        x.legendStep = 0;
        p.push_back(x);
    }
    {
        auto x = nbmChart("snow_liquid_ratio", "Snow Liquid Ratio");
        x.needs = [=] (int hour) { return std::vector<GfsData::Need>{{hour, nbmWant("f", "SNOWLR", "surface", atHour(hour))}}; };
        x.fill = [] (const Grids& g) { return pick(g, "f"); };
        x.ramp = Ramp{{{0, QColor{"#b5368f"}}, {5, QColor{"#d9435f"}}, {8, QColor{"#ee7a47"}}, {10, QColor{"#f6e04a"}}, {13, QColor{"#a9d98a"}}, {16, QColor{"#55b6a8"}}, {20, QColor{"#2b7fc0"}}, {30, QColor{"#5b43a8"}}}};
        x.fillTitle = "Inches of snow for an inch of water (x to 1)";
        x.legendStep = 5;
        p.push_back(x);
    }
    {   // coverage: the 1 hour chance of thunder in the bands the forecasters use (isolated 10-20 %, scattered 30-50 %, numerous from 60 %)
        auto x = chance("tstm_coverage", "Thunderstorm Coverage", "TSTM", "surface", accWindow(1), "probability forecast", "Thunderstorm coverage in the hour: isolated, scattered, numerous");
        x.ramp = Ramp{{{0, QColor{255, 255, 255, 0}}, {9.9, QColor{255, 255, 255, 0}}, {10, QColor{"#ffe97a"}}, {29.9, QColor{"#ffe97a"}}, {30, QColor{"#f09a2e"}}, {59.9, QColor{"#f09a2e"}}, {60, QColor{"#c4262c"}}, {100, QColor{"#c4262c"}}}};
        x.legendStep = 0;
        p.push_back(x);
    }
    p.push_back(chance("prob_tstm", "Thunderstorm Probability", "TSTM", "surface", accWindow(1), "probability forecast", "Chance of a thunderstorm in the hour (%)"));
    {
        auto x = nbmChart("visibility", "2-meter Visibility");
        x.needs = [=] (int hour) { return std::vector<GfsData::Need>{{hour, nbmWant("f", "VIS", "surface", atHour(hour))}}; };
        x.fill = [] (const Grids& g) { return GfsGrid::scaled(pick(g, "f"), 1.0 / 1609.344); };
        x.ramp = visibilityRamp();
        x.palette = "vis";
        x.fillTitle = "Visibility (miles)";
        x.legendStep = 0;
        p.push_back(x);
    }
    {
        auto x = nbmChart("ceiling", "Ceiling");
        x.needs = [=] (int hour) { return std::vector<GfsData::Need>{{hour, nbmWant("f", "CEIL", "cloud ceiling", atHour(hour))}}; };
        x.fill = [] (const Grids& g) { return GfsGrid::scaled(pick(g, "f"), 3.28084); };
        x.ramp = ceilingRamp();
        x.palette = "ceiling";
        x.fillTitle = "Ceiling (feet)";
        x.legendStep = 0;
        p.push_back(x);
    }
    {
        auto x = nbmChart("echo_top", "Echo Top Height");
        x.needs = [=] (int hour) { return std::vector<GfsData::Need>{{hour, nbmWant("f", "RETOP", "cloud top", atHour(hour))}}; };
        x.fill = [] (const Grids& g) {   // where there is no echo the blend writes a huge number, not a missing value
            auto out = GfsGrid::scaled(pick(g, "f"), 3.28084 / 1000.0);
            for (auto& v : out.values) {
                if (v > 80.0f || v < 0.0f) {
                    v = std::nanf("");
                }
            }
            return out;
        };
        x.ramp = echoTopRamp();
        x.palette = "echo_top";
        x.fillTitle = "Echo top (thousands of feet)";
        x.legendStep = 10;
        p.push_back(x);
    }
    {   // the number of hours with precipitation in the last 12: the hourly amounts counted where there is at least 0.01 inch (the blend has the hourly amounts to hour 36)
        auto x = nbmChart("precip_duration", "Precipitation duration");
        x.needs = [=] (int hour) {
            std::vector<GfsData::Need> out;
            for (int k = std::max(hour - 11, 1); k <= hour; k++) {
                out.push_back({k, nbmWant("d" + std::to_string(k), "APCP", "surface", window(k, 1, "acc"))});
            }
            return out;
        };
        x.derive = [] (Grids& g, const Context&) {
            GfsGrid::Grid count;
            for (const auto& [key, grid] : g) {
                if (key.size() >= 2 && key[0] == 'd' && std::isdigit(static_cast<unsigned char>(key[1]))) {
                    if (count.empty()) {
                        count = grid;
                        std::fill(count.values.begin(), count.values.end(), 0.0f);
                    }
                    for (size_t i = 0; i < count.values.size(); i++) {
                        count.values[i] = std::isnan(grid.values[i]) || std::isnan(count.values[i]) ? std::nanf("") : count.values[i] + (grid.values[i] >= 0.254f ? 1.0f : 0.0f);
                    }
                }
            }
            g["count"] = std::move(count);
        };
        x.fill = [] (const Grids& g) { return pick(g, "count"); };
        if (const auto * bands = magPalette("duration")) {
            x.ramp = *bands;
        }
        x.palette = "duration";
        x.fillTitle = "Hours with precipitation in the last 12 (0.01 in or more in the hour)";
        x.legendStep = 0;
        p.push_back(x);
    }
    for (const auto& [id, label, miles, meters] : {std::tuple{"prob_vis_5mi", "Probability of Visibility 5 miles or less", "5 miles", "8046.73"}, {"prob_vis_3mi", "Probability of Visibility less than 3 miles", "3 miles", "4828.03"},
                                                   {"prob_vis_2mi", "Probability of Visibility less than 2 miles", "2 miles", "3218.69"}, {"prob_vis_1mi", "Probability of Visibility less than 1 mile", "1 mile", "1609.34"}}) {
        p.push_back(chance(id, label, "VIS", "surface", now, (std::string{"prob <"} + meters).c_str(), (std::string{"Chance of visibility under "} + miles + " (%)").c_str()));
    }
    for (const auto& [id, label, feet, meters] : {std::tuple{"prob_ceil_1000ft", "Probability of Ceiling Less than 1000 feet", "1000 feet", "304.8"}, {"prob_ceil_2000ft", "Probability of Ceiling Less than 2000 feet", "2000 feet", "609.6"},
                                                  {"prob_ceil_3000ft", "Probability of Ceiling 3000 feet or less", "3000 feet", "914.5"}, {"prob_ceil_6500ft", "Probability of Ceiling 6500 feet or less", "6500 feet", "2011.68"}}) {
        p.push_back(chance(id, label, "CEIL", "cloud ceiling", now, (std::string{"prob <"} + meters).c_str(), (std::string{"Chance of a ceiling under "} + feet + " (%)").c_str()));
    }
}

}

}  // namespace detail
}  // namespace GfsChart
