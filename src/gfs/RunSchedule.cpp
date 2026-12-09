// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#include "gfs/RunSchedule.h"
#include <algorithm>
#include <mutex>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QStandardPaths>

namespace {
    std::mutex lock;
    std::map<std::string, std::map<std::string, int>> samples;   // model -> run id -> minutes
    bool loaded{false};

    void load() {
        if (loaded) {
            return;
        }
        loaded = true;
        QFile in{QString::fromStdString(RunSchedule::file())};
        if (!in.open(QIODevice::ReadOnly)) {
            return;
        }
        const auto root = QJsonDocument::fromJson(in.readAll()).object();
        for (auto model = root.begin(); model != root.end(); ++model) {
            const auto runs = model.value().toObject();
            for (auto run = runs.begin(); run != runs.end(); ++run) {
                samples[model.key().toStdString()][run.key().toStdString()] = run.value().toInt();
            }
        }
    }

    void save() {
        QJsonObject root;
        for (const auto& [model, runs] : samples) {
            QJsonObject one;
            for (const auto& [id, minutes] : runs) {
                one[QString::fromStdString(id)] = minutes;
            }
            root[QString::fromStdString(model)] = one;
        }
        QDir{}.mkpath(QString::fromStdString(RunSchedule::file()).section('/', 0, -2));
        QSaveFile out{QString::fromStdString(RunSchedule::file())};
        if (out.open(QIODevice::WriteOnly)) {
            out.write(QJsonDocument{root}.toJson(QJsonDocument::Compact));
            out.commit();
        }
    }
}

std::string RunSchedule::file() {
    return (QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/servers/run-schedule.json").toStdString();
}

void RunSchedule::record(const std::string& model, const std::string& runId, int minutes) {
    if (minutes < 0 || minutes > 24 * 60) {   // (a file touched again long after, or a clock far off: not the time the run appeared)
        return;
    }
    const std::lock_guard guard{lock};
    load();
    auto& runs = samples[model];
    runs[runId] = minutes;
    while (runs.size() > 48) {   // (the ids sort by time: the oldest go)
        runs.erase(runs.begin());
    }
    save();
}

bool RunSchedule::known(const std::string& model, const std::string& runId) {
    const std::lock_guard guard{lock};
    load();
    const auto found = samples.find(model);
    return found != samples.end() && found->second.count(runId) != 0;
}

RunSchedule::Expected RunSchedule::of(std::vector<int> minutes) {
    Expected out;
    if (minutes.empty()) {
        return out;
    }
    std::sort(minutes.begin(), minutes.end());
    out.typical = minutes[minutes.size() / 2];
    out.late = minutes[std::min(minutes.size() - 1, static_cast<size_t>(static_cast<double>(minutes.size()) * 0.9))];
    return out;
}

RunSchedule::Expected RunSchedule::expected(const std::string& model, int cycleHour) {
    const std::lock_guard guard{lock};
    load();
    const auto found = samples.find(model);
    if (found == samples.end()) {
        return {};
    }
    std::vector<int> same, all;
    for (const auto& [id, minutes] : found->second) {
        all.push_back(minutes);
        if (id.size() == 10 && std::atoi(id.substr(8, 2).c_str()) == cycleHour) {
            same.push_back(minutes);
        }
    }
    if (same.size() >= 3) {
        return of(same);
    }
    return all.size() >= 3 ? of(all) : Expected{};
}
