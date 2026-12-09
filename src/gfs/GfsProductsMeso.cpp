// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

// The mesoanalysis fields (SFCOA-HRRR and the RRFS's RRFSD).
#include "gfs/GfsChartInternal.h"

namespace GfsChart {
namespace detail {

namespace {
    std::vector<GfsData::Want> upperWants(bool hrrr, const char * level) {
        return {want("z", hrrr ? "HGT" : "hght", level), want("t", hrrr ? "TMP" : "tmpk", level), want("u", hrrr ? "UGRD" : "uwin", level), want("v", hrrr ? "VGRD" : "vwin", level)};
    }
    void celsius(Grids& g) {   // the temperature in degrees C for its lines (whichever the file gave)
        if (!g.count("t")) {
            return;
        }
        auto tc = g.at("t");
        const bool kelvin = std::any_of(tc.values.begin(), tc.values.end(), [] (float v) { return v > 150.0f && v < 400.0f; });
        for (auto& v : tc.values) {
            v -= kelvin ? 273.15f : 0.0f;
        }
        g["tc"] = std::move(tc);
    }
    // the winds averaged to cells of about `degrees` (and once more over their neighbors): the divergence of a 3 km analysis's own winds is all small cells, at this scale it is the jet's
    GfsGrid::Grid broad(const GfsGrid::Grid& in, double degrees) {
        const int n = std::max(1, static_cast<int>(std::lround(degrees / in.step)));
        GfsGrid::Grid out;
        out.columns = in.columns / n;
        out.rows = in.rows / n;
        out.step = in.step * n;
        out.lon0 = in.lon0 + 0.5 * (n - 1) * in.step;
        out.lat0 = in.lat0 - 0.5 * (n - 1) * in.step;
        out.values.assign(static_cast<size_t>(out.columns) * static_cast<size_t>(out.rows), std::nanf(""));
        for (int row = 0; row < out.rows; row++) {
            for (int col = 0; col < out.columns; col++) {
                double sum = 0.0;
                int count = 0;
                for (int r = row * n; r < (row + 1) * n; r++) {
                    for (int c = col * n; c < (col + 1) * n; c++) {
                        if (const float v = in.at(c, r); std::isfinite(v)) {
                            sum += v;
                            count++;
                        }
                    }
                }
                if (2 * count >= n * n) {
                    out.values[static_cast<size_t>(row) * static_cast<size_t>(out.columns) + static_cast<size_t>(col)] = static_cast<float>(sum / count);
                }
            }
        }
        return GfsGrid::smoothed(out, 1);
    }
    // divergence of those, in 1e-5 per second, on the winds' own grid again
    GfsGrid::Grid broadDivergence(const GfsGrid::Grid& u, const GfsGrid::Grid& v) {
        const auto coarse = GfsGrid::scaled(GfsGrid::divergence(broad(u, 0.4), broad(v, 0.4)), 1e5);
        auto out = u;
        for (int row = 0; row < out.rows; row++) {
            for (int col = 0; col < out.columns; col++) {
                out.values[static_cast<size_t>(row) * static_cast<size_t>(out.columns) + static_cast<size_t>(col)] = coarse.sample(out.lon0 + col * out.step, out.lat0 - row * out.step);
            }
        }
        return out;
    }
}

void mesoProducts(std::vector<Product>& p, const char * source) {
    struct Spec {
        const char * id;
        const char * label;
        const char * variable;   // "name" or "u_name|v_name" for a vector drawn as its length
        double scale;
        double offset;           // value * scale + offset = the chart's unit
        Quantity quantity;
        const char * title;
        double step;
    };
    const Ramp cin{{{-300.0, QColor{"#4b1f6f"}}, {-200.0, QColor{"#6c3fa0"}}, {-100.0, QColor{"#4a78c8"}}, {-50.0, QColor{"#7fb8e6"}}, {-25.0, QColor{"#bfe4f2"}}, {-5.0, QColor{191, 228, 242, 0}}, {0.0, QColor{191, 228, 242, 0}}}};
    const Ramp index{{{0.0, QColor{0, 0, 40, 0}}, {0.5, QColor{0, 0, 40, 0}}, {1.0, QColor{60, 170, 90}}, {2.0, QColor{230, 220, 60}}, {4.0, QColor{240, 150, 40}}, {8.0, QColor{220, 40, 40}},
                      {12.0, QColor{170, 30, 150}}, {20.0, QColor{255, 255, 255}}}};
    const Ramp stp = Ramp{{{0.0, QColor{0, 0, 40, 0}}, {0.25, QColor{0, 0, 40, 0}}, {0.5, QColor{40, 60, 200}}, {1.0, QColor{60, 170, 90}}, {2.0, QColor{230, 220, 60}}, {3.0, QColor{240, 150, 40}},
                           {5.0, QColor{220, 40, 40}}, {8.0, QColor{170, 30, 150}}, {12.0, QColor{255, 255, 255}}}};
    const Ramp lapse{{{4.0, QColor{"#2f5aa8"}}, {5.5, QColor{"#7fb8e6"}}, {6.5, QColor{"#e8e0a0"}}, {7.5, QColor{"#f0a63a"}}, {8.5, QColor{"#d63a2a"}}, {10.0, QColor{"#7a1a6a"}}}};
    const Ramp height{{{0.0, QColor{"#2f5aa8"}}, {500.0, QColor{"#7fb8e6"}}, {1000.0, QColor{"#bfe4cf"}}, {1500.0, QColor{"#f1e27a"}}, {2000.0, QColor{"#f0a63a"}}, {3000.0, QColor{"#d63a2a"}}, {4500.0, QColor{"#7a1a6a"}}}};
    const Ramp angle{{{0.0, QColor{"#7a1a6a"}}, {30.0, QColor{"#d63a2a"}}, {60.0, QColor{"#f0a63a"}}, {90.0, QColor{"#7fcf7f"}}, {120.0, QColor{"#7fb8e6"}}, {180.0, QColor{"#2f5aa8"}}}};
    const Ramp mixing{{{0.0, QColor{"#a98a5a"}}, {4.0, QColor{"#dcd29a"}}, {8.0, QColor{"#a9d98a"}}, {12.0, QColor{"#4fb98a"}}, {16.0, QColor{"#2f8aa6"}}, {20.0, QColor{"#3a55b8"}}}};
    const std::vector<std::pair<Spec, Ramp>> specs{
        {{"sbcape", "Surface-Based CAPE", "sb_cape", 1.0, 0.0, Quantity::Other, "Surface-based CAPE (J/kg)", 500}, capeRamp()},
        {{"mlcape", "Mixed-Layer CAPE (lowest 100 mb)", "ml_cape", 1.0, 0.0, Quantity::Other, "Mixed-layer CAPE (J/kg)", 500}, capeRamp()},
        {{"mucape", "Most Unstable CAPE", "mu_cape", 1.0, 0.0, Quantity::Other, "Most unstable CAPE (J/kg)", 500}, capeRamp()},
        {{"sbcin", "Surface-Based CIN", "sb_cinh", 1.0, 0.0, Quantity::Other, "Surface-based CIN (J/kg)", 50}, cin},
        {{"mlcin", "Mixed-Layer CIN", "ml_cinh", 1.0, 0.0, Quantity::Other, "Mixed-layer CIN (J/kg)", 50}, cin},
        {{"mucin", "Most Unstable CIN", "mu_cinh", 1.0, 0.0, Quantity::Other, "Most unstable CIN (J/kg)", 50}, cin},
        {{"dcape", "Downdraft CAPE", "dcape", 1.0, 0.0, Quantity::Other, "Downdraft CAPE (J/kg)", 500}, capeRamp()},
        {{"srh_0_1km", "0-1 km Storm Relative Helicity", "srh_0_1km", 1.0, 0.0, Quantity::Other, "0-1 km storm relative helicity (m2/s2)", 0}, helicityRamp()},
        {{"srh_0_3km", "0-3 km Storm Relative Helicity", "srh_0_3km", 1.0, 0.0, Quantity::Other, "0-3 km storm relative helicity (m2/s2)", 0}, helicityRamp()},
        {{"srh_eff", "Effective Storm Relative Helicity", "srh_eff", 1.0, 0.0, Quantity::Other, "Effective storm relative helicity (m2/s2)", 0}, helicityRamp()},
        {{"stp_eff", "Significant Tornado Parameter (effective layer)", "stp_eff", 1.0, 0.0, Quantity::Other, "STP, effective layer: over 1, most significant tornadoes with a supercell", 1}, stp},
        {{"stp_fix", "Significant Tornado Parameter (fixed layer)", "stp_fix", 1.0, 0.0, Quantity::Other, "STP, fixed layer: over 1, most significant tornadoes with a supercell", 1}, stp},
        {{"scp", "Supercell Composite Parameter", "scp", 1.0, 0.0, Quantity::Other, "Supercell composite parameter (right movers)", 2}, index},
        {{"ship", "Significant Hail Parameter", "shp", 1.0, 0.0, Quantity::Other, "Significant hail parameter: over 1, significant hail", 1}, stp},
        {{"ehi_0_1km", "0-1 km Energy Helicity Index", "ehi_0_1km", 1.0, 0.0, Quantity::Other, "Energy helicity index, 0-1 km", 1}, index},
        {{"ehi_0_3km", "0-3 km Energy Helicity Index", "ehi_0_3km", 1.0, 0.0, Quantity::Other, "Energy helicity index, 0-3 km", 1}, index},
        {{"dcp", "Derecho Composite Parameter", "dcp", 1.0, 0.0, Quantity::Other, "Derecho composite parameter", 1}, index},
        {{"shear_0_6km", "0-6 km Bulk Wind Shear", "shear_0_6km_u|shear_0_6km_v", 1.943844, 0.0, Quantity::Other, "0-6 km bulk shear (kt)", 10}, shearRamp()},
        {{"shear_0_1km", "0-1 km Bulk Wind Shear", "shear_0_1km_u|shear_0_1km_v", 1.943844, 0.0, Quantity::Other, "0-1 km bulk shear (kt)", 10}, shearRamp()},
        {{"effective_shear", "Effective Bulk Wind Difference", "effective_shear_u|effective_shear_v", 1.943844, 0.0, Quantity::Other, "Effective bulk wind difference (kt)", 10}, shearRamp()},
        {{"mean_wind_0_6km", "0-6 km Mean Wind", "mean_wind_0_6km_u|mean_wind_0_6km_v", 1.943844, 0.0, Quantity::Other, "0-6 km mean wind (kt)", 10}, windSpeed()},
        {{"lapse_700_500", "700-500 mb Lapse Rate", "lapse_rate_700_500hPa", 1.0, 0.0, Quantity::Other, "700-500 mb lapse rate (K/km)", 1}, lapse},
        {{"lapse_0_3km", "0-3 km Lapse Rate", "lapse_rate_0_3km", 1.0, 0.0, Quantity::Other, "0-3 km lapse rate (K/km)", 1}, lapse},
        {{"temp_2m", "2 m Temperature", "tmpk_2m", 1.0, -273.15, Quantity::Temperature, "2 m temperature", 5}, temperature()},
        {{"dewpoint_2m", "2 m Dewpoint", "dwpk_2m", 1.0, -273.15, Quantity::Temperature, "2 m dewpoint", 5}, dewpoint()},
        {{"rh_2m", "2 m Relative Humidity", "relh_2m", 1.0, 0.0, Quantity::Other, "2 m relative humidity (%)", 10}, humidity()},
        {{"mixr_2m", "2 m Mixing Ratio", "mixr_2m", 1000.0, 0.0, Quantity::Other, "2 m water vapor mixing ratio (g/kg)", 2}, mixing},
        {{"thetae_2m", "2 m Equivalent Potential Temperature", "thetae_2m", 1.0, 0.0, Quantity::Other, "2 m equivalent potential temperature (K)", 10}, thetaERamp()},
        {{"pwat", "Precipitable Water", "pwat", 1.0, 0.0, Quantity::Other, "Precipitable water (mm)", 10}, precipitableWater()},
        {{"lcl_ml", "Mixed-Layer LCL Height", "ml_lcl_hght_agl", 1.0, 0.0, Quantity::Other, "Mixed-layer LCL height above ground (m)", 500}, height},
        {{"lfc_sb", "Surface-Based LFC Height", "sb_lfc_hght_agl", 1.0, 0.0, Quantity::Other, "Surface-based LFC height above ground (m)", 1000}, height},
        {{"fzl", "Freezing Level Height", "fzl_hght_agl", 1.0, 0.0, Quantity::Other, "Freezing level above ground (m)", 500}, height},
        {{"critical_angle", "Critical Angle", "critical_angle", 1.0, 0.0, Quantity::Other, "Critical angle (degrees; near 90 favors low level rotation)", 30}, angle},
    };
    const bool hrrr = std::string{source} == "HRRR";   // (HRRR: only the upper-air maps of the analysis)
    for (const auto& [spec, ramp] : specs) {
        if (hrrr) {
            break;
        }
        Product x;
        x.source = source;
        x.id = spec.id;
        x.label = spec.label;
        const std::string variable = spec.variable;
        const auto bar = variable.find('|');
        x.wants = {GfsData::Want{"a", variable.substr(0, bar), "", "", "", ""}};
        if (bar != std::string::npos) {
            x.wants.push_back(GfsData::Want{"b", variable.substr(bar + 1), "", "", "", ""});
        }
        const double scale = spec.scale, offset = spec.offset;
        const bool vector = bar != std::string::npos;
        x.fill = [scale, offset, vector] (const Grids& g) {
            auto out = pick(g, "a");
            const GfsGrid::Grid * second = vector ? &g.at("b") : nullptr;
            for (size_t i = 0; i < out.values.size(); i++) {
                const double v = vector ? std::hypot(static_cast<double>(out.values[i]), static_cast<double>(second->values[i])) : static_cast<double>(out.values[i]);
                out.values[i] = std::isfinite(v) ? static_cast<float>(v * scale + offset) : std::nanf("");
            }
            return out;
        };
        x.ramp = ramp;
        x.quantity = spec.quantity;
        x.fillTitle = spec.title;
        x.legendStep = spec.step;
        p.push_back(x);
    }
    // ---- the analysis's own maps, the pair SPC's mesoanalysis page leads with: the 500 mb height / temperature / wind and the sea level pressure / surface wind. Each in two looks: the chart
    // house style (shaded by the wind speed or the pressure, with a color bar), and SPC's own (lines only: black heights and pressure lines, red dashed temperature, barbs; the file's variables
    // `hght`, `tmpk`, `uwin` and `vwin` hold the levels as bands: the model's nc_levels / nc_variable rules)
    const auto upper = [source, hrrr] (const char * id, const char * label, bool spc) {
        Product x;
        x.source = source;
        x.id = id;
        x.label = label;
        x.wants = upperWants(hrrr, "500 mb");
        x.derive = [] (Grids& g, const Context&) {
            celsius(g);
        };
        ContourSet height;
        height.key = "z";
        height.scale = 1.0;
        height.interval = 60;
        height.title = "Height (m)";
        height.color = QColor{30, 30, 30};
        height.smoothKm = 30;   // (a 3 km analysis: unsmoothed lines follow every ridge)
        ContourSet temp;
        temp.key = "tc";
        temp.scale = 1.0;
        temp.interval = 4;
        temp.title = "Temperature (C)";
        temp.color = QColor{209, 73, 91};
        temp.dashed = true;
        temp.smoothKm = 40;
        x.contours = {height, temp};
        x.barbU = "u";
        x.barbV = "v";
        if (spc) {
            x.linesOnly = true;
            x.fill = speedOf("u", "v");
            x.fillTitle = "500 mb height (m MSL, black), temperature (C, red) and wind (kt)";
        } else {
            x.fill = speedOf("u", "v");
            x.ramp = windSpeed();
            x.fillTitle = "500 mb wind speed (kt)";
            x.legendStep = 10;
        }
        return x;
    };
    if (!hrrr) {
        p.push_back(upper("500_ht_temp_wnd", "500mb Height, Temperature and Wind (analysis)", false));
    }
    p.push_back(upper("500_ht_temp_wnd_spc", "500mb Height, Temperature and Wind (SPC style)", true));
    // 850 mb, laid out as SPC's page has it: black heights every 30 m, the temperature every 2 C (red above freezing, blue at and below), the wind's barbs, and its speed from 25 kt every 5 kt
    // (SPC hatches that area: here lines, and in the house look shading too)
    const auto low = [source, hrrr] (const char * id, const char * label, bool spc) {
        Product x;
        x.source = source;
        x.id = id;
        x.label = label;
        x.wants = upperWants(hrrr, "850 mb");
        x.derive = [] (Grids& g, const Context&) {
            celsius(g);
            if (g.count("u") && g.count("v")) {
                g["spd"] = speedOf("u", "v")(g);
            }
        };
        ContourSet height;
        height.key = "z";
        height.interval = 30;
        height.title = "Height (m)";
        height.color = QColor{30, 30, 30};
        height.width = 1.6;
        height.uniform = true;
        height.smoothKm = 30;
        ContourSet temp;
        temp.key = "tc";
        temp.interval = 2;
        temp.title = "Temperature (C)";
        temp.color = QColor{209, 54, 54};
        temp.colorBelow = QColor{48, 84, 214};
        temp.split = 0.5;
        temp.dashed = true;
        temp.uniform = true;
        temp.smoothKm = 40;
        ContourSet isotach;
        isotach.key = "spd";
        isotach.interval = 5;
        isotach.minimum = 25;
        isotach.title = "Wind speed (kt)";
        isotach.color = QColor{130, 50, 175};   // (not to be taken for a height line)
        isotach.uniform = true;
        isotach.smoothKm = 30;
        x.contours = {isotach, temp, height};
        x.barbU = "u";
        x.barbV = "v";
        x.fill = speedOf("u", "v");
        if (spc) {
            x.linesOnly = true;
            x.fillTitle = "850 mb height (m MSL, black), temperature (C) and wind (kt, lines from 25)";
        } else {
            x.ramp = Ramp{{{0.0, QColor{236, 236, 230}}, {24.9, QColor{236, 236, 230}}, {25.0, QColor{150, 230, 235}}, {35.0, QColor{70, 160, 240}}, {45.0, QColor{60, 190, 200}},
                           {55.0, QColor{130, 110, 200}}, {70.0, QColor{150, 60, 220}}, {85.0, QColor{130, 20, 130}}}};
            x.fillTitle = "850 mb wind speed, 25 kt and over";
            x.legendStep = 10;
        }
        return x;
    };
    if (!hrrr) {
        p.push_back(low("850_ht_temp_wnd", "850mb Height, Temperature and Wind (analysis)", false));
    }
    p.push_back(low("850_ht_temp_wnd_spc", "850mb Height, Temperature and Wind (SPC style)", true));
    if (hrrr) {   // the jet, laid out as SPC's page has it: black heights every 60 m, the wind's barbs, its speed from 60 kt every 10 (SPC hatches that area: here lines), and magenta divergence from 2 every 2 (1e-5 /s) (HRRR only: the mesoanalysis files have 250 mb, not 300)
        Product x;
        x.source = source;
        x.id = "300_ht_temp_wnd_spc";   // (named as the other two, so the map treats it as one of the analysis maps)
        x.label = "300mb Height, Divergence and Wind (SPC style)";
        x.wants = {want("z", "HGT", "300 mb"), want("u", "UGRD", "300 mb"), want("v", "VGRD", "300 mb")};
        x.derive = [] (Grids& g, const Context&) {
            if (g.count("u") && g.count("v")) {
                g["spd"] = speedOf("u", "v")(g);
                g["div"] = broadDivergence(g.at("u"), g.at("v"));
            }
        };
        ContourSet height;
        height.key = "z";
        height.interval = 60;
        height.title = "Height (m)";
        height.color = QColor{30, 30, 30};
        height.width = 1.6;
        height.uniform = true;
        height.smoothKm = 40;
        ContourSet isotach;
        isotach.key = "spd";
        isotach.interval = 10;
        isotach.minimum = 60;
        isotach.title = "Wind speed (kt)";
        isotach.color = QColor{60, 120, 210};
        isotach.uniform = true;
        isotach.smoothKm = 40;
        ContourSet spread;
        spread.key = "div";
        spread.interval = 2;
        spread.minimum = 2;
        spread.title = "Divergence (1e-5 /s)";
        spread.color = QColor{225, 40, 215};
        spread.width = 1.6;
        spread.uniform = true;
        spread.smoothKm = 40;
        x.contours = {isotach, spread, height};
        x.barbU = "u";
        x.barbV = "v";
        x.fill = speedOf("u", "v");
        x.linesOnly = true;
        x.fillTitle = "300 mb height (m MSL, black), divergence (1e-5 /s, magenta) and wind (kt, blue lines from 60)";
        p.push_back(x);
    }
    const auto surface = [source] (const char * id, const char * label, bool spc) {
        Product x;
        x.source = source;
        x.id = id;
        x.label = label;
        const bool mixed = spc && std::string{source} == "SFCOA";
        x.wants = {want("u", "uwin_10m", ""), want("v", "vwin_10m", "")};
        if (mixed) {
            x.extras = {{"HRRR", GfsData::Want{"p", "MSLMA", "mean sea level", "", "", ""}, "HRRR sea level pressure"}};
        } else {
            x.wants.push_back(want("p", "pres_msl", ""));
        }
        auto isobars = pressure();
        isobars.smoothKm = 20;
        x.contours = {isobars};
        x.barbU = "u";
        x.barbV = "v";
        if (spc) {
            x.linesOnly = true;
            x.fill = [] (const Grids& g) { return GfsGrid::scaled(pick(g, "p"), 0.01); };
            x.fillTitle = "Sea level pressure (mb) and 10 m wind (kt)";
        } else {
            x.fill = [] (const Grids& g) { return GfsGrid::scaled(pick(g, "p"), 0.01); };
            x.ramp = seaLevelPressure();
            x.fillTitle = "Sea level pressure (mb)";
            x.legendStep = 4;
        }
        return x;
    };
    if (hrrr) {
        return;
    }
    p.push_back(surface("pmsl_wnd", "Sea Level Pressure and Surface Wind (analysis)", false));
    p.push_back(surface("pmsl_wnd_spc", std::string{source} == "SFCOA" ? "Surface Wind (SFCOA) and Sea Level Pressure (HRRR), SPC style" : "Sea Level Pressure and Surface Wind (SPC style)", true));
}

}  // namespace detail
}  // namespace GfsChart
