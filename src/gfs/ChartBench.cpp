// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#include "gfs/ChartBench.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <map>
#include <set>
#include <QFile>
#include <QImage>
#include <QTextStream>
#include "gfs/ChartHours.h"
#include "gfs/GfsChart.h"
#include "gfs/GfsModels.h"
#include "gfs/GfsRender.h"

namespace {
    // the stages, in the order they happen: the columns of the table
    const std::vector<std::string> stages{"find run", "read data", "other runs", "extras", "overlays read", "options", "after read", "prepare", "before probe", "probe", "fill", "overlays", "coastlines", "barbs", "contours", "text", "cut", "png"};

    std::string csv(std::string text) {
        if (text.find_first_of(",\"\n") == std::string::npos) {
            return text;
        }
        std::string out{"\""};
        for (const char c : text) {
            if (c == '"') {
                out += "\"\"";
            } else if (c != '\n') {
                out += c;
            }
        }
        return out + "\"";
    }

    // the rows already written: model|chart|mode
    std::set<std::string> done(const std::string& path) {
        std::set<std::string> out;
        QFile file{QString::fromStdString(path)};
        if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
            return out;
        }
        QTextStream in{&file};
        in.readLine();   // (the header)
        while (!in.atEnd()) {
            const auto parts = in.readLine().split(',');
            if (parts.size() > 4) {
                out.insert((parts[0] + "|" + parts[2] + "|" + parts[4]).toStdString());
            }
        }
        return out;
    }

    // of the chart's hours (its period's, the model's), the one nearest the hour wanted, not the first (no period has ended at hour 0, and some fields are not in it)
    int hourFor(const std::string& model, const std::string& param, int wanted) {
        const auto hours = ChartHours::rules(model, param, 0, ChartHours::modelHours(model, 0)).hours;
        int best = -1;
        for (const int h : hours) {
            if (h > 0 && (best < 0 || std::abs(h - wanted) < std::abs(best - wanted))) {
                best = h;
            }
        }
        return best < 0 ? wanted : best;
    }
}

void ChartBench::run(const Plan& plan) {
    std::vector<std::string> models = plan.models;
    if (models.empty()) {
        for (const auto& def : GfsModels::all()) {
            if (def.group != "Archive") {
                models.push_back(def.id);
            }
        }
    }
    const auto already = done(plan.out);
    QFile file{QString::fromStdString(plan.out)};
    const bool fresh = !file.exists() || file.size() == 0;
    if (!file.open(QIODevice::Append | QIODevice::Text)) {
        std::fprintf(stderr, "chartbench: cannot write %s\n", plan.out.c_str());
        return;
    }
    if (fresh) {
        std::string header = "model,group,chart,hour,mode,ok,total ms";
        for (const auto& s : stages) {
            header += "," + s + " ms";
        }
        header += ",width,height,png bytes,error\n";
        file.write(header.c_str());
        file.flush();
    }
    int count = 0;
    for (const auto& entry : models) {
        // the first `perGroup` charts of each group of the picker; "<model>=<chart>/<chart>...": those charts only
        const auto equals = entry.find('=');
        const std::string model = entry.substr(0, equals);
        std::set<std::string> only;
        for (size_t at = equals; at != std::string::npos && at + 1 < entry.size();) {
            const auto next = entry.find('/', at + 1);
            only.insert(entry.substr(at + 1, next == std::string::npos ? std::string::npos : next - at - 1));
            at = next;
        }
        std::map<std::string, int> taken;
        std::vector<std::pair<std::string, std::string>> charts;   // group, id
        for (const auto& product : GfsChart::products()) {
            if (product.source == model && (only.empty() ? taken[GfsChart::category(product)]++ < plan.perGroup : only.count(product.id) != 0)) {
                charts.emplace_back(GfsChart::category(product), product.id);
            }
        }
        const std::string sector = GfsChart::regionalModel(model) ? "AREA" : "CONUS";
        GfsRender::Session session;
        // the run: the one in the runs file for the model, else its newest (written there, so a second pass draws the same run)
        std::string cycle;
        if (!plan.runs.empty()) {
            QFile runs{QString::fromStdString(plan.runs)};
            if (runs.open(QIODevice::ReadOnly | QIODevice::Text)) {
                for (const auto& line : QString::fromUtf8(runs.readAll()).split('\n', Qt::SkipEmptyParts)) {
                    const auto parts = line.split(' ');
                    if (parts.size() == 2 && parts[0].toStdString() == model) {
                        cycle = parts[1].toStdString();
                    }
                }
                runs.close();
            }
            if (cycle.empty()) {
                std::string hour, date;
                if (GfsRender::latestCycle(model, hour, "", &date) && date.size() == 8 && hour.size() >= 2) {   // (the hour as "12Z")
                    cycle = date + hour.substr(0, 2);
                    if (runs.open(QIODevice::Append | QIODevice::Text)) {
                        runs.write((model + " " + cycle + "\n").c_str());
                    }
                }
            }
        }
        for (const auto& [group, id] : charts) {
            const int hour = hourFor(model, id, plan.hour);
            for (const std::string mode : {"first", "viewer", "map"}) {
                if (already.count(model + "|" + id + "|" + mode) != 0 || (!plan.modes.empty() && plan.modes.find(mode) == std::string::npos)) {
                    continue;
                }
                std::map<std::string, double> times;
                GfsRender::Variant variant;
                variant.timesOut = &times;
                GfsChart::Probe probe;
                GfsChart::VectorLines vectors;
                QImage picture;
                if (mode == "map") {   // as the master map's layer asks (ModelChartLayer::render)
                    variant.bare = true;
                    variant.noBarbs = true;
                    variant.width = 1500;
                    variant.vectorOut = &vectors;
                    variant.imageReady = [&picture] (const QImage& made) { picture = made; };
                    variant.imageOnly = true;
                }
                std::string error;
                const auto started = std::chrono::steady_clock::now();
                QByteArray bytes;
                try {
                    bytes = GfsRender::png(session, model, id, sector, cycle, hour, {}, error, &probe, variant);
                } catch (const std::exception& problem) {
                    error = problem.what();
                }
                const double total = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
                if (picture.isNull() && !bytes.isEmpty() && mode != "map") {
                    picture.loadFromData(bytes, "PNG");
                }
                if (!plan.pictures.empty() && mode == "viewer" && !bytes.isEmpty()) {   // (a set to compare with another build's)
                    QFile saved{QString::fromStdString(plan.pictures + "/" + model + "_" + id + ".png")};
                    if (saved.open(QIODevice::WriteOnly)) {
                        saved.write(bytes);
                    }
                }
                const bool ok = !bytes.isEmpty();
                std::string row = csv(model) + "," + csv(group) + "," + csv(id) + "," + std::to_string(hour) + "," + mode + "," + (ok ? "1" : "0") + "," + std::to_string(std::lround(total));
                for (const auto& s : stages) {
                    const auto found = times.find(s);
                    row += "," + (found == times.end() ? std::string{} : std::to_string(std::lround(found->second)));
                }
                row += "," + std::to_string(picture.width()) + "," + std::to_string(picture.height()) + "," + std::to_string(mode == "map" ? 0 : bytes.size()) + "," + csv(ok ? std::string{} : error.substr(0, 200)) + "\n";
                file.write(row.c_str());
                file.flush();
                count++;
                std::fprintf(stderr, "chartbench %d: %s %s F%d %s %s %.0f ms%s\n", count, model.c_str(), id.c_str(), hour, mode.c_str(), ok ? "ok" : "FAILED", total, ok ? "" : (" " + error.substr(0, 120)).c_str());
                if (!ok && mode == "first") {
                    break;   // (the others would fail the same way)
                }
            }
        }
    }
    std::fprintf(stderr, "chartbench: done, %d rows\n", count);
}
