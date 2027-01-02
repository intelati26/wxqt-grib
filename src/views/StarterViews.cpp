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
layers = radar/mrms, winter/ice, severe/warnings, obs/airports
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

[tornado]
label = Tornado
note = Tornado chances from the ensemble, then the ingredients of one model
area = CONUS
hours = 12
layers = radar/mrms, radar/mrms-rotation, severe/spc-outlook, severe/warnings, severe/mcd, severe/storm-reports
charts = Rotating storms (REFS) | REFS:refc_paintball, REFS:prob_uphl_75, REFS:max_uphl, REFS:prob_refc_40
charts = Ingredients (RRFS) | RRFS:stp, RRFS:helicity_1km, RRFS:helicity_3km, RRFS:sbcape_wind

[wind]
label = Damaging wind
note = One model's storms, its gusts and its strongest downdrafts
area = CONUS
hours = 12
layers = radar/mrms, severe/probsevere, severe/spc-outlook, severe/warnings, severe/mcd, severe/storm-reports
charts = Gusts and downdrafts (RRFS) | RRFS:sim_radar_comp, RRFS:10m_wnd_sfc_gust, RRFS:max_downdraft, RRFS:sbcape_wind

[hail]
label = Hail
note = The significant hail parameter and one model's instability, then the ensemble's rotating updrafts
area = CONUS
hours = 12
layers = radar/mrms, radar/mrms-hail, severe/probsevere, severe/spc-outlook, severe/warnings, severe/storm-reports
charts = Ingredients (RRFS) | RRFS:ship, RRFS:sbcape_wind, RRFS:helicity_3km, RRFS:sim_radar_comp
charts = Rotating updrafts (REFS) | REFS:max_uphl, REFS:prob_uphl_75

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
        } else if (key == "map area") {
            view.mapArea = value.toStdString();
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

namespace {
    bool areaThere(const std::string& area) {
        double lat = 0, lon = 0, km = 0;
        std::string name;
        GfsChart::Sector box;
        return placeKm(area) > 0.0 || GfsChart::sector(area) != nullptr || GfsChart::parseLocalId(area, lat, lon, km, name) || GfsChart::parseBoxId(area, box);
    }

    // one line, with nothing in it that the format reads as something else
    QString plain(const std::string& text, bool inList) {
        auto t = QString::fromStdString(text);
        for (auto& c : t) {
            if (c.isSpace() || (inList && (c == ',' || c == '|'))) {
                c = ' ';
            }
        }
        return t.simplified();
    }
}

std::string format(const View& view) {
    QStringList lines{"[" + QString::fromStdString(view.id) + "]", "label = " + plain(view.label, false)};
    if (!view.note.empty()) {
        lines << "note = " + plain(view.note, false);
    }
    lines << "area = " + QString::fromStdString(view.area);
    if (!view.mapArea.empty() && view.mapArea != view.area) {
        lines << "map area = " + QString::fromStdString(view.mapArea);
    }
    if (view.hours > 0) {
        lines << "hours = " + QString::number(view.hours);
    }
    if (!view.layers.empty()) {
        QStringList ids;
        for (const auto& id : view.layers) {
            ids << QString::fromStdString(id);
        }
        lines << "layers = " + ids.join(", ");
    }
    for (const auto& set : view.charts) {
        QStringList panes;
        for (const auto& [model, chart] : set.panes) {
            panes << QString::fromStdString(model + ":" + chart);
        }
        lines << "charts = " + plain(set.name, true) + " | " + panes.join(", ");
    }
    return (lines.join('\n') + "\n").toStdString();
}

std::string put(const std::string& text, const View& view) {
    const auto wanted = QString::fromStdString(view.id);
    QStringList before, comments, after;
    int part = 0;   // 0 before the view, 1 in it, 2 after it
    auto lines = QString::fromStdString(text).split('\n');
    while (!lines.isEmpty() && lines.back().trimmed().isEmpty()) {
        lines.removeLast();
    }
    for (const auto& line : lines) {
        const auto t = line.trimmed();
        if (t.startsWith('[')) {
            const bool same = t.endsWith(']') && t.mid(1, t.size() - 2).trimmed() == wanted;
            part = part == 0 && same ? 1 : part == 1 ? 2 : part;
        }
        if (part == 1) {
            if (t.startsWith('#')) {
                comments << line;
            }
        } else {
            (part == 0 ? before : after) << line;
        }
    }
    while (!before.isEmpty() && before.back().trimmed().isEmpty()) {
        before.removeLast();
    }
    QString out = before.isEmpty() ? QString{} : before.join('\n') + "\n\n";
    out += QString::fromStdString(format(view));
    if (!comments.isEmpty()) {
        out += comments.join('\n') + "\n";
    }
    if (!after.isEmpty()) {
        out += "\n" + after.join('\n') + "\n";
    }
    return out.toStdString();
}

View withPart(const std::vector<View>& own, const std::string& name, const View& part) {
    const auto label = plain(name, false);
    View view;
    if (const auto found = std::find_if(own.begin(), own.end(), [&] (const View& v) { return QString::fromStdString(v.label).compare(label, Qt::CaseInsensitive) == 0; }); found != own.end()) {
        view = *found;
    } else {
        QString id = "my-";   // (never the id of one of the program's, whose place it would take)
        for (const auto c : label.toLower()) {
            id += c.isLetterOrNumber() ? c : QChar{'-'};
        }
        view.id = id.toStdString();
        for (int n = 2; std::any_of(own.begin(), own.end(), [&view] (const View& v) { return v.id == view.id; }); n++) {
            view.id = (id + "-" + QString::number(n)).toStdString();
        }
        view.label = label.toStdString();
        view.area = part.layers.empty() ? part.area : part.mapArea;
    }
    if (!part.layers.empty()) {
        view.layers = part.layers;
        view.mapArea = part.mapArea;
    }
    for (const auto& set : part.charts) {
        if (!view.layers.empty() && view.mapArea.empty()) {   // (the map stays where it was)
            view.mapArea = view.area;
        }
        view.area = part.area;
        view.hours = part.hours;
        if (std::any_of(view.charts.begin(), view.charts.end(), [&set] (const ChartSet& s) { return s.panes == set.panes; })) {
            continue;   // kept already
        }
        auto added = set;
        for (int n = 2; std::any_of(view.charts.begin(), view.charts.end(), [&added] (const ChartSet& s) { return s.name == added.name; }); n++) {
            added.name = set.name + " " + std::to_string(n);
        }
        view.charts.push_back(added);
    }
    return view;
}

void dropMissing(View& view, std::vector<std::string>& problems) {
    if (!view.mapArea.empty() && !areaThere(view.mapArea)) {
        problems.push_back(view.label + ": there is no area " + view.mapArea + " for its map");
        view.mapArea.clear();
    }
    if (!areaThere(view.area)) {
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
