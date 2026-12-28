// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#include "gfs/RunSchedule.h"
#include <algorithm>
#include <iterator>
#include <mutex>
#include <set>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTimeZone>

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

bool RunSchedule::runsAt(const std::string& model, int cycleHour) {
    const std::lock_guard guard{lock};
    load();
    const auto found = samples.find(model);
    if (found == samples.end()) {
        return true;
    }
    std::set<long long> hours;   // the runs on record, hours since 1970
    for (const auto& entry : found->second) {
        auto t = QDateTime::fromString(QString::fromStdString(entry.first), "yyyyMMddHH");
        t.setTimeZone(QTimeZone::utc());
        if (t.isValid()) {
            hours.insert(t.toSecsSinceEpoch() / 3600);
        }
    }
    if (hours.empty()) {
        return true;
    }
    int without = 0;
    for (long long day = *hours.begin() / 24; day <= *hours.rbegin() / 24; day++) {
        const long long at = day * 24 + cycleHour;
        if (hours.count(at) != 0) {
            return true;
        }
        const auto after = hours.upper_bound(at);
        if (after != hours.end() && *after - at <= 3 && after != hours.begin() && at - *std::prev(after) <= 3) {
            without++;
        }
    }
    return without < 2;
}

RunSchedule::Next RunSchedule::next(const std::string& model, int cycleHours, long long newest, long long now) {
    Next out;
    if (cycleHours <= 0 || cycleHours > 24 || newest <= 0) {
        return out;
    }
    auto run = newest;
    const auto hourOf = [] (long long t) { return static_cast<int>(t / 3600 % 24); };
    do {
        run += cycleHours * 3600LL;
    } while (!runsAt(model, hourOf(run)) && run - newest < 24 * 3600LL);
    const auto wait = expected(model, hourOf(run));
    if (wait.typical < 0) {
        return out;
    }
    const auto late = run + (wait.late + 15) * 60LL;
    if (now - late > 48 * 3600LL) {
        return out;
    }
    out.run = run;
    out.expected = run + wait.typical * 60LL;
    out.late = late;
    return out;
}

std::string RunSchedule::text(const Next& next, long long now, const std::function<std::string(long long)>& clock) {
    if (next.run == 0) {
        return {};
    }
    const int hour = static_cast<int>(next.run / 3600 % 24);
    const auto name = (hour < 10 ? "0" : "") + std::to_string(hour) + "Z run";
    if (next.isLate(now)) {
        return name + " late: nothing yet (due by " + clock(next.late) + ")";
    }
    const auto usual = " (usually " + clock(next.expected) + ")";
    const auto minutes = (next.expected - now + 59) / 60;
    if (minutes <= 0) {
        return name + " due any minute" + usual;
    }
    return name + " in ~" + (minutes < 60 ? std::to_string(minutes) + " min" : std::to_string(minutes / 60) + " h " + std::to_string(minutes % 60) + " min") + usual;
}
