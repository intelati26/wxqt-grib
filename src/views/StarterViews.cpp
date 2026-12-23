// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#include "views/StarterViews.h"
#include <algorithm>
#include <QFile>
#include <QStandardPaths>
#include <QStringList>
#include "gfs/GfsChart.h"

namespace StarterViews {

const char * builtInText() {
    return R"VIEWS(
[now]
label = Now
note = Radar, warnings, discussions and airport observations round your location
area = place 600
layers = radar/mrms, severe/warnings, severe/mcd, severe/mpd, obs/airports

[quick]
label = Quick look
note = The GFS at 1 degree: small files, so four charts come quickly
area = CONUS
hours = 24
charts = Four charts | GFS1:500_vort_ht, GFS1:precip_type, GFS1:850_temp_ht, GFS1:mslp_10m_wind

[winter]
label = Winter storm
note = Totals run from each model's own start, so they do not all cover the same hours
area = CONUS
hours = 48
layers = radar/mrms, severe/warnings, obs/airports
charts = Snow by model | WPC-PPP:ppp_48h_median, NBM:snow_ptot, RRFS:snow_total, GFS1:snowdepth_pos_ptot
charts = The storm (GFS) | GFS1:precip_type, GFS1:850_temp_ht, GFS1:snow_depth, GFS1:10m_wnd_2m_temp

[severe]
label = Severe storms
note = The ensemble's chances first, then one model's ingredients
area = CONUS
hours = 12
layers = radar/mrms, severe/spc-outlook, severe/warnings, severe/mcd, severe/storm-reports
charts = Ensemble chances (REFS) | REFS:refc_paintball, REFS:prob_uphl_75, REFS:max_uphl, REFS:prob_refc_40
charts = Ingredients (RRFS) | RRFS:sim_radar_comp, RRFS:sbcape_wind, RRFS:helicity_3km, RRFS:stp

[rain]
label = Heavy rain
note = The charts by model are the 24 hours ending at the same time
area = CONUS
hours = 24
layers = radar/mrms, severe/warnings, severe/mpd, rivers/gauges
charts = 24 hour rain by model | WPC-PPP:ppp_24h_qpf_expected, GFS1:precip_p24, RRFS:precip_p24, HRRR:precip_p24
charts = Moisture and lift (GFS) | GFS1:mslp_pwat, GFS1:precip_type, GFS1:500_vort_ht, GFS1:850_temp_ht

[tropical]
label = Tropical
note = Active storms and outlook areas, and the winds and moisture round them
area = ATLANTIC
hours = 48
layers = tropical/storms, tropical/outlook, tropical/windprob, tropical/spaghetti
charts = Atlantic (GFS) | GFS1:850_vort_ht, GFS1:shear_850_200, GFS1:mslp_pwat, GFS1:mslp_10m_wind

[fire]
label = Fire weather
note = Dry air, gusts and smoke
area = CONUS
hours = 24
layers = severe/warnings, obs/airports
charts = Humidity, gusts, smoke (RRFS) | RRFS:2m_rh_10m_wnd_derived, RRFS:10m_wnd_sfc_gust, RRFS:smoke_sfc, RRFS:smoke_column

[air]
label = Air quality
note = Fine particles, ozone and smoke
area = CONUS
hours = 12
layers = air/airnow
charts = Particles, ozone and smoke | AQM:pm25_aqm_bc, AQM:ozone_aqm_bc, RRFS:smoke_sfc, RRFS:vis
)VIEWS";
}

std::vector<View> parse(const std::string& text, std::vector<std::string>& problems) {
    std::vector<View> out;
    int number = 0;
    bool skipping = true;   // before the first [id], and after a bad one
    for (const auto& raw : QString::fromStdString(text).split('\n')) {
        number++;
        const auto line = raw.trimmed();
        const auto fail = [&problems, number] (const QString& why) { problems.push_back(("line " + QString::number(number) + ": " + why).toStdString()); };
        if (line.isEmpty() || line.startsWith('#')) {
            continue;
        }
        if (line.startsWith('[')) {
            const auto id = line.endsWith(']') ? line.mid(1, line.size() - 2).trimmed() : QString{};
            skipping = id.isEmpty();
            if (skipping) {
                fail("a view starts with its id in brackets, [winter]");
            } else {
                View v;
                v.id = v.label = id.toStdString();
                out.push_back(v);
            }
            continue;
        }
        const auto equals = line.indexOf('=');
        if (skipping || equals < 1) {
            fail(skipping ? "outside a view" : "not \"name = value\"");
            continue;
        }
        const auto key = line.left(equals).trimmed().toLower(), value = line.mid(equals + 1).trimmed();
        auto& view = out.back();
        if (key == "label") {
            view.label = value.toStdString();
        } else if (key == "note") {
            view.note = value.toStdString();
        } else if (key == "area") {
            view.area = value.toStdString();
        } else if (key == "hours") {
            bool ok = false;
            const int hours = value.toInt(&ok);
            if (ok && hours >= 0 && hours <= 384) {
                view.hours = hours;
            } else {
                fail("hours is a number from 0 to 384");
            }
        } else if (key == "layers") {
            for (const auto& id : value.split(',', Qt::SkipEmptyParts)) {
                view.layers.push_back(id.trimmed().toStdString());
            }
        } else if (key == "charts") {
            ChartSet set;
            const auto bar = value.indexOf('|');
            set.name = bar < 0 ? "Charts" : value.left(bar).trimmed().toStdString();
            for (const auto& item : value.mid(bar + 1).split(',', Qt::SkipEmptyParts)) {
                const auto model = item.section(':', 0, 0).trimmed(), chart = item.section(':', 1).trimmed();
                if (model.isEmpty() || chart.isEmpty()) {
                    fail("a chart is model:chart, not \"" + item.trimmed() + "\"");
                } else if (set.panes.size() == 4) {
                    fail("four charts at the most; left out " + item.trimmed());
                } else {
                    set.panes.emplace_back(model.toStdString(), chart.toStdString());
                }
            }
            if (!set.panes.empty()) {
                view.charts.push_back(set);
            }
        } else {
            fail("no such setting: " + key);
        }
    }
    return out;
}

double placeKm(const std::string& area) {
    const auto text = QString::fromStdString(area).simplified();
    if (text != "place" && !text.startsWith("place ")) {
        return 0.0;
    }
    const double km = text.section(' ', 1, 1).toDouble();
    return km > 0.0 ? std::clamp(km, 100.0, 5000.0) : 600.0;
}

std::string userFile() {
    return (QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/starter-views.txt").toStdString();
}

std::vector<View> merged(std::vector<View> views, const std::vector<View>& own) {
    for (const auto& v : own) {
        const auto found = std::find_if(views.begin(), views.end(), [&v] (const View& old) { return old.id == v.id; });
        if (found != views.end()) {
            *found = v;
        } else {
            views.push_back(v);
        }
    }
    return views;
}

void dropMissing(View& view, std::vector<std::string>& problems) {
    if (placeKm(view.area) == 0.0 && GfsChart::sector(view.area) == nullptr) {
        problems.push_back(view.label + ": there is no area " + view.area + "; CONUS is shown");
        view.area = "CONUS";
    }
    for (auto& set : view.charts) {
        std::erase_if(set.panes, [&] (const auto& pane) {
            if (GfsChart::product(pane.second, pane.first) != nullptr) {
                return false;
            }
            problems.push_back(view.label + ": there is no chart " + pane.first + ":" + pane.second);
            return true;
        });
    }
    std::erase_if(view.charts, [] (const ChartSet& set) { return set.panes.empty(); });
}

std::vector<View> all(std::vector<std::string>& problems) {
    auto views = parse(builtInText(), problems);
    if (QFile file{QString::fromStdString(userFile())}; file.open(QIODevice::ReadOnly)) {
        views = merged(std::move(views), parse(file.readAll().toStdString(), problems));
    }
    for (auto& view : views) {
        dropMissing(view, problems);
    }
    return views;
}

}  // namespace StarterViews
