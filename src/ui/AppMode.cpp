// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#include "ui/AppMode.h"
#include <algorithm>
#include "util/Utility.h"

std::function<void()> AppMode::changed;

bool AppMode::simple() {
    return Utility::readPref(preference, "false") == "true";
}

void AppMode::set(bool simple) {
    Utility::writePref(preference, simple ? "true" : "false");
    if (changed) {
        changed();
    }
}

const std::vector<std::string>& AppMode::pages() {
    static const std::vector<std::string> list{
        "baseline_settings_black_48dp.png",     // Settings
        "baseline_star_black_48dp.png",         // Start from...
        "baseline_warning_black_48dp.png",      // Severe Dashboard
        "baseline_cloud_black_48dp.png",        // GOES imagery
        "baseline_date_range_black_48dp.png",   // Hourly Forecast
        "baseline_info_black_48dp.png",         // WFO Text products
        "baseline_info_black_48dp.png#4",       // Help
        "spc_sum.png",                          // SPC Convective Outlook Summary
        "wpc_rainfall.png",                     // WPC Rainfall Outlook Summary
        "uswarn.png",                           // US Alerts
        "nwsobs.png#2",                         // Surface observations
        "mcd_tile.png",                         // MRMS radar
        "fmap.png#2",                           // Master map
        "ncep.png",                             // Model Viewer
        "tropstorm.png",                        // Tropical cyclones
    };
    return list;
}

const std::vector<std::string>& AppMode::models() {
    static const std::vector<std::string> list{"GFS", "IFS", "NBM", "HRRR", "RRFS", "GEFS", "REFS"};
    return list;
}

const std::vector<std::string>& AppMode::charts() {
    static const std::vector<std::string> list{
        // radar, the ground, rain and snow, storms, aloft
        "sim_radar_comp", "10m_wnd_2m_temp", "2m_temp_10m_wnd", "2m_dewpoint", "2m_dewp_10m_wnd", "2m_temp_anom", "10m_wnd_sfc_gust", "10m_wnd_gust", "cloud_layers", "total_cloud_cover", "vis",
        "visibility", "precip_p06", "precip_p24", "precip_ptot", "precip_type", "850_temp_mslp_precip_type", "snow_total", "snow_ptot", "snow_depth", "sbcape_wind", "tstm_prob", "500_vort_ht", "500_wnd_ht",
        "850_temp_ht", "850_wnd_ht", "250_wnd_ht",
        // the ensembles
        "pct50_2m_temp_range", "gust_range", "ens_range_snow_p24", "prob_precip_1in", "ens_2m_temp", "ens_precip_p24", "ens_prob_precip_6h_1in", "ens_snow_total_mean", "prob_refc_40",
        "prob_uphl_75", "ens_cape", "ens_500_vort_ht"};
    return list;
}

bool AppMode::offersPage(const std::string& id) {
    const auto& list = pages();
    return !simple() || std::find(list.begin(), list.end(), id) != list.end();
}
