// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#include "gfs/GfsData.h"
#include "gfs/RunSchedule.h"
#include "util/Utility.h"
#include <QCryptographicHash>
#include "gfs/GdalRaster.h"
#include "gfs/GribDecode.h"
#include "gfs/IconGrid.h"
#include "gfs/Hdf5Range.h"
#include "gfs/TarReader.h"
#include "gfs/GfsModels.h"
#include "gfs/OmFile.h"
#include "gfs/Servers.h"
#include <QUrl>
#include "gfs/OmGrid.h"
#include "gfs/WrfGrid.h"
#include "gfs/WpcPppLoader.h"
#include "util/NetPriority.h"
#include <cctype>
#include <algorithm>
#include <chrono>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <future>
#include <map>
#include <memory>
#include <mutex>
#include <thread>
#include <set>
#include <tuple>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QThread>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QSaveFile>
#include <QRegularExpression>
#include <QTimeZone>

namespace {
    std::string pad(int value, int width) {
        auto text = std::to_string(value);
        return std::string(static_cast<size_t>(std::max<int>(0, width - static_cast<int>(text.size()))), '0') + text;
    }
}

std::vector<int> GfsData::forecastHours() {
    std::vector<int> hours;
    for (int h = 0; h <= 240; h += 3) {
        hours.push_back(h);
    }
    for (int h = 246; h <= 384; h += 6) {
        hours.push_back(h);
    }
    return hours;
}

namespace {
    // A want whose forecast is "tmax-day:<n>" is the blend's 12 hour maximum temperature of the n-th day of the run, which ends at 00Z after that day: its window is 12 hours that end 24 n less the run's hour
    // from the run (0-12 for a 12Z run, 12-24 for a 00Z run, 4-16 for 08Z), and only the runs from 00Z to 12Z have it. It is made into that record here, where the run is known, and left out for a run that has none
    bool runRelative(const std::vector<GfsData::Need>& needs) {
        return std::any_of(needs.begin(), needs.end(), [] (const GfsData::Need& n) { return n.want.forecast.rfind("tmax-day:", 0) == 0 || n.want.forecast.rfind("pop12-day:", 0) == 0; });
    }
    std::vector<GfsData::Need> resolvedNeeds(const GfsData::Run& run, const std::vector<GfsData::Need>& needs) {
        std::vector<GfsData::Need> out;
        const int cycle = std::atoi(run.cycle.c_str());
        for (auto need : needs) {
            const bool tmax = need.want.forecast.rfind("tmax-day:", 0) == 0, pop = need.want.forecast.rfind("pop12-day:", 0) == 0;   // (pop12-day: the 12 hour chance of precipitation of the same window)
            if (tmax || pop) {
                const int end = 24 * std::atoi(need.want.forecast.c_str() + (tmax ? 9 : 10)) - cycle;
                if (cycle > 12 || end < 12) {
                    continue;
                }
                need.hour = end;
                need.want.forecast = std::to_string(end - 12) + "-" + std::to_string(end) + (tmax ? " hour max fcst" : " hour acc fcst");
            }
            out.push_back(std::move(need));
        }
        return out;
    }
}

namespace {
    // What to tell a person when a run has no index for an hour: which model, which run and hour (and the time it is valid), and the likely reason and the way on, not file names
    std::string notAvailable(const GfsData::Source& source, const GfsData::Run& run, int hour) {
        auto start = QDateTime::fromString(QString::fromStdString(run.id()), "yyyyMMddHH");
        start.setTimeZone(QTimeZone::utc());
        const auto valid = start.addSecs(3600LL * hour);
        const double sinceRun = start.secsTo(QDateTime::currentDateTimeUtc()) / 3600.0;
        std::string text = source.id + " F" + pad(hour, 3) + " (valid " + valid.toString("ddd d MMM HH").toStdString() + "Z) is not available from the " + start.toString("HH").toStdString() + "Z " +
                           start.toString("d MMM").toStdString() + " run.\n";
        const auto * def = GfsModels::find(source.id);
        const int last = def != nullptr && def->runLength ? def->runLength(std::atoi(run.cycle.c_str())) : -1;
        if (last >= 0 && hour > last) {   // a run that never goes that far (the shorter 06 and 18Z runs)
            text += "This run only goes to F" + pad(last, 3) + ": the " + run.cycle + "Z runs are shorter. Choose an earlier hour, or a run that goes further (00Z or 12Z).";
        } else if (valid > QDateTime::currentDateTimeUtc().addSecs(3600LL * 24 * 21)) {
            text += "That is beyond what the model has published.";
        } else if (sinceRun < source.lagHours + 12) {
            text += "The run may still be posting its later hours: try again in a few minutes, or choose an earlier hour or the previous run.";
        } else {
            text += "The server does not have that hour (or could not be reached). Choose an earlier hour or another run, or try again.";
        }
        return text;
    }
}

namespace {
    // ---- WRF-format runs on this computer (Source::Wrf)
    struct WrfRunFiles {
        QDateTime init;                    // the first file's time
        std::map<int, QString> files;      // forecast hour -> file
        qint64 modified{0};
        QString folder;
    };

    void wrfExpand(const QString& base, const QStringList& parts, int at, QStringList& out) {
        if (at == parts.size()) {
            out << base;
            return;
        }
        const auto& part = parts[at];
        if (part.contains('*') || part.contains('?') || part.contains('[')) {
            for (const auto& name : QDir{base.isEmpty() ? "/" : base}.entryList(QStringList{part}, QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
                wrfExpand(base + "/" + name, parts, at + 1, out);
            }
        } else if (!part.isEmpty()) {
            const auto next = base + "/" + part;
            if (QFileInfo::exists(next)) {
                wrfExpand(next, parts, at + 1, out);
            }
        } else {
            wrfExpand(base, parts, at + 1, out);
        }
    }

    // every run the folders have, found again after a few seconds (the listing of a folder of a run being made changes)
    std::vector<WrfRunFiles> wrfRuns(const std::vector<std::string>& patterns) {
        static std::mutex mutex;
        static std::map<std::string, std::pair<qint64, std::vector<WrfRunFiles>>> kept;
        std::string key;
        for (const auto& p : patterns) {
            key += p + "\n";
        }
        const std::lock_guard lock{mutex};
        const auto now = QDateTime::currentSecsSinceEpoch();
        if (auto it = kept.find(key); it != kept.end() && now - it->second.first < 10) {
            return it->second.second;
        }
        std::vector<WrfRunFiles> runs;
        static const QRegularExpression stamp{"_(\\d{4})-(\\d{2})-(\\d{2})_(\\d{2})[:_](\\d{2})[:_](\\d{2})$"};
        for (auto pattern : patterns) {
            auto text = QString::fromStdString(pattern).trimmed();
            if (text.startsWith("~/")) {
                text = QDir::homePath() + text.mid(1);
            }
            QStringList folders;
            wrfExpand(QString{}, text.split('/'), 0, folders);
            for (const auto& folder : folders) {
                WrfRunFiles run;
                run.folder = folder;
                for (const auto& info : QDir{folder}.entryInfoList(QStringList{"wrfout_d01_*"}, QDir::Files, QDir::Name)) {
                    const auto m = stamp.match(info.fileName());
                    if (!m.hasMatch() || info.size() < 1000) {
                        continue;
                    }
                    const QDateTime t{QDate{m.captured(1).toInt(), m.captured(2).toInt(), m.captured(3).toInt()}, QTime{m.captured(4).toInt(), m.captured(5).toInt(), m.captured(6).toInt()}, QTimeZone::utc()};
                    if (!run.init.isValid() || t < run.init) {
                        run.init = t;
                    }
                    run.files[static_cast<int>(t.toSecsSinceEpoch())] = info.absoluteFilePath();   // by valid time for now
                    run.modified = std::max(run.modified, info.lastModified().toSecsSinceEpoch());
                }
                if (!run.init.isValid()) {
                    continue;
                }
                std::map<int, QString> byHour;
                for (const auto& [seconds, path] : run.files) {
                    byHour[static_cast<int>(std::llround((static_cast<double>(seconds) - static_cast<double>(run.init.toSecsSinceEpoch())) / 3600.0))] = path;
                }
                run.files = byHour;
                runs.push_back(run);
            }
        }
        kept[key] = {now, runs};
        return runs;
    }

    // the run of that day and hour (the one with the most files when several folders have it)
    const WrfRunFiles * wrfFind(const std::vector<WrfRunFiles>& runs, const GfsData::Run& run) {
        const WrfRunFiles * best = nullptr;
        for (const auto& r : runs) {
            if (r.init.toString("yyyyMMdd").toStdString() == run.date && r.init.toString("HH").toStdString() == run.cycle && (best == nullptr || r.files.size() > best->files.size())) {
                best = &r;
            }
        }
        return best;
    }

    // One variable of a WRF file as the floats gdal makes of it (its bands, the levels of a 3-D one, one after the other)
    bool wrfRead(const std::string& gdalBin, const QString& cacheFolder, const QString& file, const QString& variable, int& columns, int& rows, int& bands, std::vector<float>& values, std::string& error) {
        const auto scratch = cacheFolder + "/wrf_" + QString::number(reinterpret_cast<quintptr>(QThread::currentThreadId()), 16) + "_" + QString::number(QDateTime::currentMSecsSinceEpoch(), 16) + "_" + variable;
        const auto rawPath = scratch + ".raw", hdrPath = scratch + ".hdr";
        const auto cleanup = [&] {
            QFile::remove(rawPath);
            QFile::remove(hdrPath);
            QFile::remove(rawPath + ".aux.xml");
        };
        QProcess translate;
        translate.start(QString::fromStdString(gdalBin) + "/gdal_translate", QStringList{"-q", "-of", "ENVI", "-ot", "Float32", "NETCDF:\"" + file + "\":" + variable, rawPath});
        translate.waitForFinished(300000);
        if (translate.exitStatus() != QProcess::NormalExit || translate.exitCode() != 0) {
            error = "gdal failed on " + variable.toStdString() + " of " + QFileInfo{file}.fileName().toStdString() + ": " + translate.readAllStandardError().trimmed().toStdString();
            cleanup();
            return false;
        }
        QFile hdr{hdrPath};
        const auto text = hdr.open(QIODevice::ReadOnly) ? QString::fromUtf8(hdr.readAll()) : QString{};
        const auto number = [&text] (const QString& key) {
            const auto m = QRegularExpression{"\\b" + key + "\\s*=\\s*([-0-9.]+)"}.match(text);
            return m.hasMatch() ? m.captured(1).toInt() : -1;
        };
        columns = number("samples");
        rows = number("lines");
        bands = std::max(1, number("bands"));
        QFile raw{rawPath};
        const QByteArray bytes = raw.open(QIODevice::ReadOnly) ? raw.readAll() : QByteArray{};
        cleanup();
        if (columns < 1 || rows < 1 || static_cast<size_t>(bytes.size()) != static_cast<size_t>(columns) * static_cast<size_t>(rows) * static_cast<size_t>(bands) * 4) {
            error = "gdal gave a field of the wrong size for " + variable.toStdString();
            return false;
        }
        values.resize(static_cast<size_t>(bytes.size()) / 4);
        std::memcpy(values.data(), bytes.constData(), static_cast<size_t>(bytes.size()));
        if (QRegularExpression{"byte order\\s*=\\s*1"}.match(text).hasMatch()) {
            for (auto& value : values) {
                unsigned char b[4];
                std::memcpy(b, &value, 4);
                std::swap(b[0], b[3]);
                std::swap(b[1], b[2]);
                std::memcpy(&value, b, 4);
            }
        }
        return true;
    }
}

std::vector<GfsData::WrfRunInfo> GfsData::wrfRunsIn(const std::vector<std::string>& folders) {
    std::vector<WrfRunInfo> out;
    for (const auto& r : wrfRuns(folders)) {
        out.push_back({r.init.toString("yyyyMMddHH").toStdString(), static_cast<int>(r.files.size()), r.folder.toStdString()});
    }
    std::sort(out.begin(), out.end(), [] (const WrfRunInfo& a, const WrfRunInfo& b) { return a.id < b.id; });
    return out;
}

bool GfsData::wrfDomain(const std::string& gdalBin, const std::vector<std::string>& folders, const std::string& runId, double& west, double& south, double& east, double& north) {
    static std::mutex mutex;
    static std::map<QString, std::array<double, 4>> kept;
    const auto runs = wrfRuns(folders);
    const WrfRunFiles * found = nullptr;
    for (const auto& r : runs) {
        if (r.init.toString("yyyyMMddHH").toStdString() == runId && (found == nullptr || r.files.size() > found->files.size())) {
            found = &r;
        }
    }
    if (found == nullptr || found->files.empty()) {
        return false;
    }
    const QString path = found->files.begin()->second;
    const QString key = QFileInfo{path}.absolutePath();
    {
        const std::lock_guard lock{mutex};
        if (const auto it = kept.find(key); it != kept.end()) {
            west = it->second[0];
            south = it->second[1];
            east = it->second[2];
            north = it->second[3];
            return true;
        }
    }
    std::vector<float> lat, lon;
    int nx = 0, ny = 0, nb = 0;
    std::string error;
    if (!wrfRead(gdalBin, QDir::tempPath(), path, "XLAT", nx, ny, nb, lat, error) || !wrfRead(gdalBin, QDir::tempPath(), path, "XLONG", nx, ny, nb, lon, error) || lat.empty() || lat.size() != lon.size()) {
        return false;
    }
    lat.resize(static_cast<size_t>(nx) * static_cast<size_t>(ny));
    lon.resize(lat.size());
    const auto [minLat, maxLat] = std::minmax_element(lat.begin(), lat.end());
    const auto [minLon, maxLon] = std::minmax_element(lon.begin(), lon.end());
    west = std::floor(*minLon * 2.0) / 2.0;
    east = std::ceil(*maxLon * 2.0) / 2.0;
    south = std::floor(*minLat * 2.0) / 2.0;
    north = std::ceil(*maxLat * 2.0) / 2.0;
    const std::lock_guard lock{mutex};
    kept[key] = {west, south, east, north};
    return true;
}

void GfsData::placesOf(const Run& run, std::string& server, std::string& movedTo) const {
    server.clear();
    movedTo.clear();
    if (source.wrf.enabled || (source.custom && source.probeFile == "none")) {
        return;
    }
    const auto urls = urlsFor(run, source.probeHour, source.probeFile);
    if (urls.empty()) {
        return;
    }
    server = Servers::nameOfUrl(urls.front());
    const auto hostOf = [] (const std::string& url) {
        return QUrl{QString::fromStdString(url)}.host().toStdString();
    };
    if (!server.empty() && !Servers::demotedBase(server).empty()) {   // a fallback was put first this run: the first place did not answer
        movedTo = hostOf(urls.front());
        return;
    }
    if (urls.size() < 2) {
        return;
    }
    const auto answers = [&] (const std::string& url) {
        const auto resolved = resolveUrl(url);
        if (resolved.empty()) {
            return false;
        }
        const auto head = config.bytes(resolved, 0, 3);
        return !head.isEmpty() && !head.startsWith("<");
    };
    if (answers(urls.front())) {
        return;
    }
    for (size_t i = 1; i < urls.size(); i++) {
        if (hostOf(urls[i]) != hostOf(urls.front()) && answers(urls[i])) {
            movedTo = hostOf(urls[i]);
            return;
        }
    }
}

// A run was not found: the server's first place may be the one that is down. The probe file of the recent cycles is asked for at each of the other places of the model's server (the first of them that
// answers, at a host other than the first's) and, if one does, that place goes first for the rest of the run of the program (Servers::promote), and the look is made again.
QDateTime GfsData::dueCycle(const QDateTime& now) const {
    const auto step = static_cast<qint64>(std::max(1, source.cycleHours)) * 3600;
    auto mark = now;
    mark.setTime(QTime{mark.time().hour() / std::max(1, source.cycleHours) * std::max(1, source.cycleHours), 0});
    for (int back = 0; back < 8; back++) {
        const auto cycle = mark.addSecs(-static_cast<qint64>(back) * step);
        if (!RunSchedule::runsAt(source.id, cycle.time().hour())) {   // (an hour the model makes no run at)
            continue;
        }
        const auto learned = RunSchedule::expected(source.id, cycle.time().hour());
        const qint64 wait = learned.typical >= 0 ? std::max(0, learned.typical - 2) * 60 : static_cast<qint64>(source.lagHours) * 3600;   // (two minutes early: the first look is made a little before the usual time)
        if (cycle.toSecsSinceEpoch() + wait <= now.toSecsSinceEpoch()) {
            return cycle;
        }
    }
    auto start = now.addSecs(-static_cast<qint64>(source.lagHours) * 3600);
    start.setTime(QTime{start.time().hour() / std::max(1, source.cycleHours) * std::max(1, source.cycleHours), 0});
    return start;
}

bool GfsData::latestRun(Run& run) const {
    if (latestRunAt(run)) {
        return true;
    }
    if (source.wrf.enabled || (source.custom && source.probeFile == "none")) {
        return false;
    }
    const auto now = QDateTime::currentDateTimeUtc();
    const auto start = dueCycle(now);
    bool promoted = false;
    for (int back = 0; back < std::min(source.cyclesToTry, 3) && !promoted; back++) {
        const auto t = start.addSecs(-static_cast<qint64>(back) * source.cycleHours * 3600);
        const Run candidate{t.toString("yyyyMMdd").toStdString(), pad(t.time().hour(), 2)};
        const auto urls = urlsFor(candidate, source.probeHour, source.probeFile);
        for (size_t i = 1; i < urls.size() && !promoted; i++) {
            if (QUrl{QString::fromStdString(urls[i])}.host() == QUrl{QString::fromStdString(urls.front())}.host()) {
                continue;
            }
            const auto resolved = resolveUrl(urls[i]);
            const auto head = resolved.empty() ? QByteArray{} : config.bytes(resolved, 0, 3);
            if (!head.isEmpty() && !head.startsWith("<")) {
                promoted = Servers::promote(urls[i]);
            }
        }
    }
    return promoted && latestRunAt(run);
}

bool GfsData::latestRunAt(Run& run) const {
    if (source.wrf.enabled) {   // the newest run the folders have
        const WrfRunFiles * newest = nullptr;
        const auto runs = wrfRuns(source.wrf.folders);
        for (const auto& r : runs) {
            if (newest == nullptr || r.init > newest->init) {
                newest = &r;
            }
        }
        if (newest == nullptr) {
            return false;
        }
        run = Run{newest->init.toString("yyyyMMdd").toStdString(), newest->init.toString("HH").toStdString()};
        return true;
    }
    const auto now = QDateTime::currentDateTimeUtc();
    // a run appears some time after its own time: start from the newest cycle that is due and go back
    const auto start = dueCycle(now);
    for (int back = 0; back < source.cyclesToTry; back++) {
        const auto t = start.addSecs(-static_cast<qint64>(back) * source.cycleHours * 3600);
        Run candidate{t.toString("yyyyMMdd").toStdString(), pad(t.time().hour(), 2)};
        if (source.custom && source.probeFile == "none") {   // a source with nothing to look at first (the observations): the run is the hour
            run = candidate;
            return true;
        }
        if (source.wholeFile) {   // no index: the first bytes of a file say the run is there
            bool there = false;
            int probeHour = source.probeHour;
            if (source.id == "WPC-PPP") {   // the portal's periods end on the 6 hourly marks of the day, so the hours a run has depend on its own hour: the first of the 24 hour product at 24 or more
                probeHour = 24 + (6 - std::atoi(candidate.cycle.c_str()) % 6) % 6;
            }
            for (const auto& url : urlsFor(candidate, probeHour, source.probeFile)) {
                const auto resolved = resolveUrl(url);
                if (resolved.empty()) {
                    continue;
                }
                const auto head = config.bytes(resolved, 0, 3);
                if (head.startsWith("GRIB") || head.startsWith("CDF") || head.startsWith("\x89HDF") || head.startsWith("{") || head.startsWith("PK") || head.startsWith("OM") || head.startsWith("./")) {
                    there = true;
                    break;
                }
            }
            if (there) {
                run = source.id == "WPC-PPP" ? WpcPppLoader::wholeRun(candidate, WpcPppLoader::whole) : candidate;
                return true;
            }
            continue;
        }
        const auto head = config.bytes(indexUrl(candidate, source.probeHour, source.probeFile), 0, 200);
        if (source.parseIndex ? head.startsWith("{") : head.startsWith("1:0:d=")) {
            run = candidate;
            return true;
        }
    }
    return false;
}

namespace {
    std::mutex loaderMutex;
    std::map<std::string, GfsData::Loader>& loaders() {
        static std::map<std::string, GfsData::Loader> list;
        return list;
    }
}

GfsData::Source::Warp GfsData::warpFor(const Run& run) const {
    Source::Warp warp = source.warp;
    if (warp.enabled && source.warpOf) {
        Source::Warp moved = warp;
        if (source.warpOf(run, moved)) {
            return moved;
        }
    }
    return warp;
}

namespace {
    GdalRaster::Options gdalOptions(const GfsData::Source::Warp& warp, const std::string& gdalBin, int band) {
        GdalRaster::Options options;
        options.gdalBin = QString::fromStdString(gdalBin);
        options.warp = {warp.enabled, warp.west, warp.south, warp.east, warp.north, warp.step};
        options.band = band;
        return options;
    }
}

namespace {
    // Winds that the files do not give toward east and north: the turn is (longitude - lon0) x cone, clockwise from the grid's axes
    struct WindTurn {
        double lon0{0.0}, cone{0.0};
    };
    std::mutex turnMutex;
    std::map<std::string, WindTurn>& turns() {   // by model id
        static std::map<std::string, WindTurn> list;
        return list;
    }

    // From a GRIB2 message's grid section: a Lambert or polar stereographic grid whose u and v are along the grid (the resolution and component flags). false: not such a grid.
    // (Rotated latitude / longitude grids are not handled.)
    bool gridWinds(const QByteArray& message, WindTurn& turn) {
        const auto * p = reinterpret_cast<const unsigned char *>(message.constData());
        const size_t size = static_cast<size_t>(message.size());
        if (size < 16 || !message.startsWith("GRIB") || p[7] != 2) {
            return false;
        }
        const auto word = [p] (size_t at) { return (static_cast<uint32_t>(p[at]) << 24) | (static_cast<uint32_t>(p[at + 1]) << 16) | (static_cast<uint32_t>(p[at + 2]) << 8) | p[at + 3]; };
        const auto degrees = [&word] (size_t at) {   // (sign and magnitude, millionths)
            const auto v = word(at);
            return ((v & 0x80000000u) ? -1.0 : 1.0) * (v & 0x7fffffffu) / 1e6;
        };
        for (size_t at = 16; at + 5 <= size;) {
            const size_t length = word(at);
            if (length < 5) {
                return false;
            }
            if (p[at + 4] == 3) {
                if (length < 65 || at + length > size) {
                    return false;
                }
                const int kind = (p[at + 12] << 8) | p[at + 13];
                if ((kind != 30 && kind != 20) || !(p[at + 46] & 0x08)) {
                    return false;
                }
                const double radians = 3.14159265358979 / 180.0;
                double lon0 = degrees(at + 51);
                turn.lon0 = lon0 > 180.0 ? lon0 - 360.0 : lon0;
                if (kind == 20) {
                    turn.cone = (p[at + 63] & 0x80) ? -1.0 : 1.0;
                    return true;
                }
                if (length < 73) {
                    return false;
                }
                const double first = degrees(at + 65) * radians, second = degrees(at + 69) * radians, quarter = 3.14159265358979 / 4.0;
                turn.cone = std::abs(first - second) < 1e-6 ? std::sin(first) : std::log(std::cos(first) / std::cos(second)) / std::log(std::tan(quarter + second / 2.0) / std::tan(quarter + first / 2.0));
                return true;
            }
            at += length;
        }
        return false;
    }

    void noteWinds(const std::string& sourceId, const QByteArray& message) {
        WindTurn turn;
        if (gridWinds(message, turn)) {
            std::lock_guard<std::mutex> lock{turnMutex};
            turns()[sourceId] = turn;
        }
    }

    bool windTurnOf(const std::string& sourceId, WindTurn& turn) {
        // SPC's mesoanalysis NetCDF has its HRRR winds turned the wrong way (against HRRR and the GFS, Dec 2026: 20 kt and more near the coasts): turned back twice as far
        if (sourceId == "SFCOA") {
            turn = {-97.5, 2.0 * std::sin(38.5 * 3.14159265358979 / 180.0)};
            return true;
        }
        std::lock_guard<std::mutex> lock{turnMutex};
        const auto found = turns().find(sourceId);
        if (found == turns().end()) {
            return false;
        }
        turn = found->second;
        return true;
    }

    // the other component of a wind: "UGRD" for "VGRD", "uwin_10m" for "vwin_10m"; "" when the name is not a component
    std::string partnerOf(const std::string& variable, bool& east) {
        static const std::pair<const char *, const char *> pairs[] = {{"UGRD", "VGRD"}, {"USTM", "VSTM"}, {"VUCSH", "VVCSH"}, {"MAXUW", "MAXVW"}, {"uwin", "vwin"}, {"uwin_10m", "vwin_10m"}};
        for (const auto& [u, v] : pairs) {
            if (variable == u || variable == v) {
                east = variable == u;
                return east ? v : u;
            }
        }
        return {};
    }

    void turnWinds(GfsGrid::Grid& u, GfsGrid::Grid& v, const WindTurn& turn) {
        if (u.values.size() != v.values.size() || u.columns <= 0) {
            return;
        }
        for (int c = 0; c < u.columns; c++) {
            const double angle = std::remainder(u.lon0 + c * u.step - turn.lon0, 360.0) * turn.cone * 3.14159265358979 / 180.0, cosine = std::cos(angle), sine = std::sin(angle);
            for (int r = 0; r < u.rows; r++) {
                const size_t at = static_cast<size_t>(r) * static_cast<size_t>(u.columns) + static_cast<size_t>(c);
                const double x = u.values[at], y = v.values[at];
                u.values[at] = static_cast<float>(cosine * x + sine * y);
                v.values[at] = static_cast<float>(cosine * y - sine * x);
            }
        }
    }
}

namespace {
    // A field's values as they are kept on disk: in bands, each band's floats split into their four bytes (all the first bytes, then the second...), which zlib packs far better than the
    // floats as they are, at its fastest level, the bands on threads of their own. An HRRR field of 8 MB: 60 ms on one thread and 4.8 MB, where zlib 6 of the plain floats was 200-330 ms and
    // 6.1 MB (the time a field just downloaded waited to be drawn). An entry kept the old way (qCompress of the plain floats) is still read.
    constexpr char packedTag[4] = {'S', 'H', 'Z', '1'};

    void inBands(int bands, const std::function<void(int)>& job) {
        std::vector<std::thread> running;
        for (int b = 1; b < bands; b++) {
            running.emplace_back(job, b);
        }
        job(0);
        for (auto& thread : running) {
            thread.join();
        }
    }

    QByteArray packValues(const std::vector<float>& values) {
        const auto cells = static_cast<uint32_t>(values.size());
        const int bands = cells >= (1u << 18) ? 8 : 1;   // (a small grid: one band, no threads)
        const uint32_t per = (cells + static_cast<uint32_t>(bands) - 1) / static_cast<uint32_t>(bands);
        std::vector<QByteArray> packed(static_cast<size_t>(bands));
        inBands(bands, [&] (int b) {
            const uint32_t from = std::min(cells, static_cast<uint32_t>(b) * per), to = std::min(cells, from + per), n = to - from;
            QByteArray split(static_cast<qsizetype>(n) * 4, Qt::Uninitialized);
            const auto * in = reinterpret_cast<const unsigned char *>(values.data() + from);
            auto * out = reinterpret_cast<unsigned char *>(split.data());
            for (uint32_t i = 0; i < n; i++) {
                for (int k = 0; k < 4; k++) {
                    out[static_cast<size_t>(k) * n + i] = in[static_cast<size_t>(i) * 4 + static_cast<size_t>(k)];
                }
            }
            packed[static_cast<size_t>(b)] = qCompress(split, 1);
        });
        QByteArray all(packedTag, 4);
        const auto word = [&all] (uint32_t v) { all.append(reinterpret_cast<const char *>(&v), 4); };
        word(static_cast<uint32_t>(bands));
        word(cells);
        for (const auto& band : packed) {
            word(static_cast<uint32_t>(band.size()));
            all += band;
        }
        return all;
    }

    // the plain floats back (either way of keeping them); empty: the entry is damaged
    QByteArray unpackValues(const QByteArray& bytes) {
        if (!bytes.startsWith(QByteArray(packedTag, 4))) {
            return qUncompress(bytes);
        }
        const auto word = [&bytes] (qsizetype at) { uint32_t v = 0; if (at + 4 <= bytes.size()) std::memcpy(&v, bytes.constData() + at, 4); return v; };
        const uint32_t bands = word(4), cells = word(8);
        if (bands == 0 || bands > 64) {
            return {};
        }
        const uint32_t per = (cells + bands - 1) / bands;
        std::vector<std::pair<qsizetype, qsizetype>> where;   // each band's start and size in bytes
        qsizetype at = 12;
        for (uint32_t b = 0; b < bands; b++) {
            const auto size = static_cast<qsizetype>(word(at));
            if (at + 4 + size > bytes.size()) {
                return {};
            }
            where.emplace_back(at + 4, size);
            at += 4 + size;
        }
        QByteArray out(static_cast<qsizetype>(cells) * 4, Qt::Uninitialized);
        std::atomic<bool> bad{false};
        inBands(static_cast<int>(bands), [&] (int b) {
            const uint32_t from = std::min(cells, static_cast<uint32_t>(b) * per), to = std::min(cells, from + per), n = to - from;
            const auto split = qUncompress(reinterpret_cast<const uchar *>(bytes.constData() + where[static_cast<size_t>(b)].first), where[static_cast<size_t>(b)].second);
            if (split.size() != static_cast<qsizetype>(n) * 4) {
                bad = true;
                return;
            }
            const auto * in = reinterpret_cast<const unsigned char *>(split.constData());
            auto * dst = reinterpret_cast<unsigned char *>(out.data()) + static_cast<size_t>(from) * 4;
            for (uint32_t i = 0; i < n; i++) {
                for (int k = 0; k < 4; k++) {
                    dst[static_cast<size_t>(i) * 4 + static_cast<size_t>(k)] = in[static_cast<size_t>(k) * n + i];
                }
            }
        });
        return bad ? QByteArray{} : out;
    }
}

namespace {
    // set on the threads of the first pass of loadFields: a field is read only when it is kept on disk (one() and oneWhole() stop where they would go to the network)
    thread_local bool keptOnly = false;
    constexpr const char * notKept = "(not kept)";
}

bool GfsData::one(const Run& run, int hour, const std::string& file, const std::vector<GfsGrid::IdxRecord>& index, const Want& want, GfsGrid::Grid& out, std::string& error) const {
    const auto * record = GfsGrid::find(index, want.variable, want.level, want.forecast, want.detail.empty() ? source.defaultDetail : want.detail, source.matchRunTime ? run.id() : std::string{});
    if (!record) {
        error = source.id + " has no " + want.variable + " " + want.level + (want.forecast.empty() ? "" : " (" + want.forecast + ")") + " in this run";
        return false;
    }
    // The name says what the field is: the model, the run, the hour, the file, the record, and how it was decoded (the grid it was warped to and which value means "no data"), so a change in
    // either is a different entry and an old one is never served in its place.
    const auto warp = warpFor(run);
    const QString decoded = (warp.enabled ? QString{"w%1_%2_%3_%4_%5"}.arg(warp.step).arg(warp.west).arg(warp.south).arg(warp.east).arg(warp.north) : QString{"p"}) + (fellBack(run) ? "_lo" : "");   // (a run read from the legacy files while the new ones are not there: its own entries)
    const QString missing = std::isnan(source.extraMissing) ? QString{} : QString{"_m%1"}.arg(static_cast<double>(source.extraMissing));
    QString name = QString::fromStdString(source.id + "_" + run.id() + "_f" + pad(hour, 3) + "_" + file + "_") + QString::fromStdString(want.variable + "_" + want.level + "_" + want.forecast + "_" + want.detail) + "_" + decoded + missing + (want.variable == "MASSDEN" || want.variable == "COLMD" || want.variable == "AEMFLX" || want.variable == "AOTK" ? "_u" : "");
    if (const double factor = source.valueScale ? source.valueScale(want) : 1.0; factor != 1.0) {   // the values are kept scaled: a field read with another scale (a model file changed) is another entry
        name += "_x" + QString::number(factor, 'g', 8);
    }
    if (want.variable == "SNOD") {   // (kept before with 9999 m of snow over water, GfsGrid::noData: those entries are not served)
        name += "_nd";
    }
    if (!want.stat.empty()) {   // an ensemble member of the same file and record is a field of its own
        name += "_" + QString::fromStdString(want.stat);
    }
    if (!want.region.empty()) {   // a part of the world is another entry than the whole of it
        name += "_r" + QString::fromStdString(want.region);
    }
    name.replace(QRegularExpression{"[^A-Za-z0-9_.-]"}, "-");
    if (name.size() > 170) {   // a file name has a limit: the head tells which run and hour (the partial file is found by it), a hash the rest
        name = name.left(110) + "_" + QString::number(qHash(name), 16);
    }
    QDir{}.mkpath(config.cacheFolder);
    const auto cachePath = config.cacheFolder + "/" + name + ".gz4";
    if (WindTurn known; !windTurnOf(source.id, known)) {   // a field kept from before: its message beside it says which way the winds are
        if (QFile kept{config.cacheFolder + "/" + name + ".grb2"}; kept.open(QIODevice::ReadOnly)) {
            noteWinds(source.id, kept.read(1024));
        }
    }
    constexpr int header = 4 + 4 + 8 + 8 + 8 + 8 + 8;   // columns, rows, lon0, lat0, step, then the record's first and last byte in the file
    QFile cached{cachePath};
    if (cached.open(QIODevice::ReadOnly)) {
        const auto all = cached.readAll();
        cached.close();
        long long storedStart = -2, storedEnd = -2;
        if (all.size() > header) {
            std::memcpy(&storedStart, all.constData() + 32, 8);
            std::memcpy(&storedEnd, all.constData() + 40, 8);
        }
        // The index says where the record is in the file now: the same place and size as when it was kept is the cheap proof that the file was not posted again (a run's files do not
        // change once published; a replaced one moves or resizes its records). Anything else is fetched again and the entry rewritten.
        if (all.size() > header && storedStart == record->start && storedEnd == record->end) {
            GfsGrid::Grid g;
            std::memcpy(&g.columns, all.constData(), 4);
            std::memcpy(&g.rows, all.constData() + 4, 4);
            std::memcpy(&g.lon0, all.constData() + 8, 8);
            std::memcpy(&g.lat0, all.constData() + 16, 8);
            std::memcpy(&g.step, all.constData() + 24, 8);
            const auto floats = unpackValues(all.mid(header));
            if (g.columns > 0 && g.rows > 0 && floats.size() == static_cast<qsizetype>(g.columns) * g.rows * 4) {
                g.values.resize(static_cast<size_t>(g.columns) * static_cast<size_t>(g.rows));
                std::memcpy(g.values.data(), floats.constData(), static_cast<size_t>(floats.size()));
                out = std::move(g);
                return true;
            }
        }
    }
    if (keptOnly) {
        error = notKept;
        return false;
    }
    const auto url = fileUrl(run, hour, file);
    auto tlap = std::chrono::steady_clock::now();
    std::string tlog;
    const auto tmark = [&] (const char * what) { const auto now = std::chrono::steady_clock::now(); tlog += std::string{" "} + what + " " + std::to_string(static_cast<int>(std::chrono::duration<double, std::milli>(now - tlap).count())); tlap = now; };
    const auto slice = config.bytes(url, record->start, record->end);
    tmark("download");
    if (slice.size() < 100 || !slice.startsWith("GRIB")) {
        error = "could not download " + want.variable + " " + want.level;
        return false;
    }
    noteWinds(source.id, slice);
    // the GRIB message stays with the decoded grid (the file made of what was downloaded for a run and hour is joined from these)
    const auto gribPath = config.cacheFolder + "/" + name + ".grb2";
    // the decoded copy is private to this call: two screens (or two tiles) decoding the same field at once must not share it
    const auto scratch = name + "_" + QString::number(reinterpret_cast<quintptr>(QThread::currentThreadId()), 16) + "_" + QString::number(QDateTime::currentMSecsSinceEpoch(), 16);
    const auto rawPath = config.cacheFolder + "/" + scratch + ".raw";
    const auto hdrPath = config.cacheFolder + "/" + scratch + ".hdr";
    const auto cleanup = [&] {
        QFile::remove(rawPath);
        QFile::remove(hdrPath);
        QFile::remove(rawPath + ".aux.xml");
    };
    {
        QSaveFile f{gribPath};   // written whole or not at all: another screen may be reading the folder
        if (!f.open(QIODevice::WriteOnly) || f.write(slice) != slice.size() || !f.commit()) {
            error = "could not write " + gribPath.toStdString();
            cleanup();
            return false;
        }
    }
    const bool rawUnits = want.variable == "MASSDEN" || want.variable == "COLMD" || want.variable == "AEMFLX" || want.variable == "AOTK";
    GfsGrid::Grid g;
    // A Lambert field (HRRR, RRFS, REFS, NBM ...) of a kind checked against GDAL is read and put on the latitude / longitude grid here: about 25 ms for an HRRR field, where gdalwarp took
    // 150. The values are GDAL's (its units too); a point lands where the projection puts it, where gdalwarp's shortcut may move it by up to an eighth of a cell. Anything else goes to GDAL.
    bool inApp = false;
    if (const auto warp = warpFor(run); warp.enabled && record->band <= 1 && !qEnvironmentVariableIsSet("WXQT_GDAL_ONLY")) {
        std::vector<float> decoded;
        Grib::Info info;
        std::string why;
        if (Grib::decode(reinterpret_cast<const uint8_t *>(slice.constData()), static_cast<size_t>(slice.size()), decoded, info, why) && !info.latLon) {
            const int units = rawUnits ? 0 : Grib::gdalUnits(info);
            if (units == 1) {
                for (auto& value : decoded) {
                    if (!std::isnan(value)) {
                        value = static_cast<float>(static_cast<double>(value) - 273.15);
                    }
                }
            }
            inApp = units >= 0 && Grib::toLatLon(info, decoded, warp.west, warp.south, warp.east, warp.north, warp.step, 9999.0f, g);   // (9999: GDAL's "no value" for GRIB)
        }
        tmark(inApp ? "in-app" : "in-app-refused");
    }
    if (!inApp) {
        std::string message;
        auto readOptions = gdalOptions(warpFor(run), config.gdalBin, 0);
        if (rawUnits) {   // (GDAL reads the particles' mass density as a temperature and subtracts 273.15, which a float does not survive: the values as the file has them)
            readOptions.extra << "--config" << "GRIB_NORMALIZE_UNITS" << "NO";
        }
        if (!GdalRaster::translate(gribPath, config.cacheFolder + "/" + scratch, readOptions, message)) {
            error = "gdal_translate failed on " + want.variable + " " + want.level + ": " + message;
            if (message.find("libaec") != std::string::npos) {   // ECMWF's CCSDS compression: only a GDAL built with libaec reads it
                error = "this GDAL cannot read CCSDS (AEC) compressed GRIB, which ECMWF's IFS and AIFS use: it was built without libaec (" + want.variable + " " + want.level + ")";
            }
            cleanup();
            return false;
        }
        tmark("gdal");
        int bands = 0;
        std::vector<float> all;
        const bool read = GdalRaster::readEnvi(rawPath, hdrPath, g, bands, all, error);
        cleanup();
        tmark("read");
        if (!read) {
            return false;
        }
        const size_t cells = static_cast<size_t>(g.columns) * static_cast<size_t>(g.rows);
        const size_t skip = static_cast<size_t>(std::max(1, record->band) - 1) * cells;   // a message of several fields (U and V together): the band of this one
        if (all.size() < skip + cells) {
            error = "the message of " + want.variable + " " + want.level + " has no field " + std::to_string(record->band);
            cleanup();
            return false;
        }
        g.values.assign(all.begin() + static_cast<std::ptrdiff_t>(skip), all.begin() + static_cast<std::ptrdiff_t>(skip + cells));
    }
    if (!record->codes.empty()) {   // a field of classes read as a yes or no (the precipitation type: is it snow?)
        std::vector<int> yes;
        for (const auto& piece : QString::fromStdString(record->codes).split(',')) {
            yes.push_back(piece.toInt());
        }
        for (auto& value : g.values) {
            if (std::abs(value) <= 1e19f && !std::isnan(value)) {
                value = std::find(yes.begin(), yes.end(), static_cast<int>(std::lround(value))) != yes.end() ? 1.0f : 0.0f;
            }
        }
    }
    const double factor = source.valueScale ? source.valueScale(want) : 1.0;
    const double shift = source.valueOffset ? source.valueOffset(want) : 0.0;
    for (auto& value : g.values) {
        const bool missing = std::abs(value) > 1e19f || value == source.extraMissing || GfsGrid::noData(want.variable, value) || (source.warp.enabled && value < -9998.5f);
        if (!missing && (factor != 1.0 || shift != 0.0)) {
            value = static_cast<float>(value * factor + shift);
        }
        if (std::abs(value) > 1e19f || value == source.extraMissing || GfsGrid::noData(want.variable, value) || (source.warp.enabled && value < -9998.5f)) {   // GRIB's missing value, and the warp's where the grid does not reach
            value = std::nanf("");
        }
    }
    QByteArray store(header, '\0');
    std::memcpy(store.data(), &g.columns, 4);
    std::memcpy(store.data() + 4, &g.rows, 4);
    std::memcpy(store.data() + 8, &g.lon0, 8);
    std::memcpy(store.data() + 16, &g.lat0, 8);
    std::memcpy(store.data() + 24, &g.step, 8);
    std::memcpy(store.data() + 32, &record->start, 8);
    std::memcpy(store.data() + 40, &record->end, 8);
    store += packValues(g.values);
    tmark("compress");
    QSaveFile keep{cachePath};
    if (keep.open(QIODevice::WriteOnly)) {
        keep.write(store);
        keep.commit();
    }
    tmark("write");
    if (qEnvironmentVariableIsSet("WXQT_TIMING")) std::fprintf(stderr, "field %s:%s (%d bytes)\n", want.variable.c_str(), tlog.c_str(), static_cast<int>(slice.size()));
    out = std::move(g);
    return true;
}

namespace {
    struct Fall {
        bool ready{false};   // the new files were there
        std::chrono::steady_clock::time_point asked;
    };
    std::mutex fallMutex;
    std::map<std::string, Fall>& fallen() {
        static std::map<std::string, Fall> list;
        return list;
    }
}

bool GfsData::fellBack(const Run& run) const {
    if (source.legacyBefore.empty() || !source.legacyFileUrl || run.id() < source.legacyBefore) {
        return false;
    }
    const auto key = source.id + "|" + run.id();
    {
        const std::lock_guard lock{fallMutex};
        const auto found = fallen().find(key);
        if (found != fallen().end() && (found->second.ready || std::chrono::steady_clock::now() - found->second.asked < std::chrono::seconds(90))) {
            return !found->second.ready;
        }
    }
    // the new files' index of the probe hour: there, the run is read as the model says
    auto url = source.fileUrl(run, source.probeHour, source.probeFile);
    if (source.indexOf) {
        url = source.indexOf(url);
    } else {
        for (const auto& ending : {source.indexReplaces}) {
            if (!ending.empty() && url.size() >= ending.size() && url.compare(url.size() - ending.size(), ending.size(), ending) == 0) {
                url.resize(url.size() - ending.size());
            }
        }
        url += source.indexSuffix;
    }
    const auto head = config.bytes(url, 0, 200);
    const bool ready = source.parseIndex ? head.startsWith("{") : head.startsWith("1:0:d=");
    const std::lock_guard lock{fallMutex};
    fallen()[key] = {ready, std::chrono::steady_clock::now()};
    return !ready;
}

bool GfsData::fellBack(const std::string& sourceId, const std::string& runId) {
    const std::lock_guard lock{fallMutex};
    const auto found = fallen().find(sourceId + "|" + runId);
    return found != fallen().end() && !found->second.ready;
}

std::vector<std::string> GfsData::urlsFor(const Run& run, int hour, const std::string& file) const {
    if (fellBack(run)) {
        return {source.legacyFileUrl(run, hour, file)};
    }
    if (source.candidates) {
        return source.candidates(run, hour, file);
    }
    return {fileUrl(run, hour, file)};
}

// a listing of a directory is kept for two minutes: the fields of one chart are all in the same one
std::string GfsData::resolveUrl(const std::string& url) const {
    const auto slash = url.rfind('/');
    if (slash == std::string::npos || url.find_first_of("?*", slash) == std::string::npos || url.find('=', slash) != std::string::npos) {   // (a "?" before a "=" is a query string, not a wildcard)
        return url;
    }
    static std::mutex mutex;
    static std::map<std::string, std::pair<std::chrono::steady_clock::time_point, std::string>> listings;
    const auto directory = url.substr(0, slash + 1);
    std::string html;
    {
        const std::lock_guard lock{mutex};
        const auto found = listings.find(directory);
        if (found != listings.end() && std::chrono::steady_clock::now() - found->second.first < std::chrono::minutes(2)) {
            html = found->second.second;
        }
    }
    if (html.empty()) {
        html = config.bytes(directory, 0, -1).toStdString();
        if (!html.empty()) {
            const std::lock_guard lock{mutex};
            listings[directory] = {std::chrono::steady_clock::now(), html};
        }
    }
    QString pattern = QRegularExpression::escape(QString::fromStdString(url.substr(slash + 1)));
    pattern.replace("\\?", "([^/\"])").replace("\\*", "([^/\"]*)");
    const QRegularExpression re{"href=\"(" + pattern + ")\""};
    // of several matches the one whose '?' and '*' hold the longest, then the largest, text (the rest of the convective day is "24hr" or "9hr", and the 4 hour period is always there too)
    std::string best;
    QString bestKey;
    auto matches = re.globalMatch(QString::fromStdString(html));
    while (matches.hasNext()) {
        const auto match = matches.next();
        QString key;
        for (int i = 2; i <= match.lastCapturedIndex(); i++) {
            key += match.captured(i);
        }
        const auto rank = QString::number(key.size()).rightJustified(3, '0') + key;
        if (best.empty() || rank > bestKey) {
            best = match.captured(1).toStdString();
            bestKey = rank;
        }
    }
    return best.empty() ? std::string{} : directory + best;
}

namespace {
    // The box of an Open-Meteo regular grid: the BBOX of the coordinate system in the meta.json beside the file (south, west, north, east); the grid's points are on its edges.
    bool omBounds(const GfsData::Config& config, const std::string& fileUrl, double& south, double& west, double& north, double& east) {
        static std::mutex mutex;
        static std::map<std::string, std::array<double, 4>> known;
        const auto metaUrl = fileUrl.substr(0, fileUrl.rfind('/') + 1) + "meta.json";
        {
            const std::lock_guard lock{mutex};
            const auto found = known.find(metaUrl);
            if (found != known.end()) {
                south = found->second[0], west = found->second[1], north = found->second[2], east = found->second[3];
                return true;
            }
        }
        const auto wkt = QJsonDocument::fromJson(config.bytes(metaUrl, 0, -1)).object().value("crs_wkt").toString();
        const auto m = QRegularExpression{"BBOX\\[\\s*([-0-9.]+)\\s*,\\s*([-0-9.]+)\\s*,\\s*([-0-9.]+)\\s*,\\s*([-0-9.]+)\\s*\\]"}.match(wkt);
        if (!m.hasMatch()) {
            return false;
        }
        south = m.captured(1).toDouble(), west = m.captured(2).toDouble(), north = m.captured(3).toDouble(), east = m.captured(4).toDouble();
        const std::lock_guard lock{mutex};
        known[metaUrl] = {south, west, north, east};
        return true;
    }
}

// A field of a source with no index (GEPS, SPC's post-processing): the file is kept whole for the run and hour (a NetCDF one is read by range), and the field is the mean or spread of its
// messages, or one of them (a member, a variable of a file of several).
// the places of a triangular grid's points (the model's lat and lon files, fetched once and kept in the cache folder as floats: the grid does not change)
bool GfsData::iconCoordinates(const Run& run, IconGrid::Coordinates& out, std::string& error) const {
    static std::mutex lock;
    static std::map<std::string, std::shared_ptr<IconGrid::Coordinates>> known;
    const std::lock_guard guard{lock};
    if (const auto found = known.find(source.id); found != known.end()) {
        out = *found->second;
        return true;
    }
    auto places = std::make_shared<IconGrid::Coordinates>();
    QDir{}.mkpath(config.cacheFolder);
    const QString path = config.cacheFolder + "/" + QString::fromStdString(source.id) + "_grid_points.bin";
    if (QFile kept{path}; kept.open(QIODevice::ReadOnly)) {   // lat and lon: a count, then the floats of each
        const auto all = kept.readAll();
        if (all.size() > 8) {
            qint64 count = 0;
            std::memcpy(&count, all.constData(), 8);
            if (count > 0 && all.size() == static_cast<qsizetype>(8 + count * 8)) {
                places->lat.resize(static_cast<size_t>(count));
                places->lon.resize(static_cast<size_t>(count));
                std::memcpy(places->lat.data(), all.constData() + 8, static_cast<size_t>(count) * 4);
                std::memcpy(places->lon.data(), all.constData() + 8 + count * 4, static_cast<size_t>(count) * 4);
                known[source.id] = places;
                out = *places;
                return true;
            }
        }
    }
    for (const bool lat : {true, false}) {
        const auto url = fileUrl(run, 0, lat ? source.unstructured.latFile : source.unstructured.lonFile);
        const auto bytes = config.bytes(url, 0, -1);
        std::vector<float> values;
        Grib::Info info;
        std::string why;
        if (bytes.size() < 100 || !Grib::decode(reinterpret_cast<const uint8_t *>(bytes.constData()), static_cast<size_t>(bytes.size()), values, info, why)) {
            error = source.id + ": the places of the grid's points could not be read from " + url + (why.empty() ? std::string{} : " (" + why + ")");
            return false;
        }
        (lat ? places->lat : places->lon) = std::move(values);
    }
    if (places->lat.empty() || places->lat.size() != places->lon.size()) {
        error = source.id + ": the files of the grid's points do not agree";
        return false;
    }
    QByteArray store;
    const qint64 count = static_cast<qint64>(places->lat.size());
    store.append(reinterpret_cast<const char *>(&count), 8);
    store.append(reinterpret_cast<const char *>(places->lat.data()), static_cast<qsizetype>(count * 4));
    store.append(reinterpret_cast<const char *>(places->lon.data()), static_cast<qsizetype>(count * 4));
    if (QSaveFile keep{path}; keep.open(QIODevice::WriteOnly)) {
        keep.write(store);
        keep.commit();
    }
    known[source.id] = places;
    out = *places;
    return true;
}

bool GfsData::oneWhole(const Run& run, int hour, const std::string& file, const Want& want, GfsGrid::Grid& out, std::string& error) const {
    const std::string variable = source.variableOf ? source.variableOf(want) : want.variable;   // what a NetCDF file calls the field
    const int timeBand = source.ncBand ? source.ncBand(run, hour, want) : 0;
    const bool tar = static_cast<bool>(source.tarMember);
    QString name = QString::fromStdString(source.id + "_" + run.id() + "_f" + pad(hour, 3) + "_" + file + "_" + ((source.netcdf || source.custom || tar || source.om.enabled || source.wrf.enabled) ? variable + ((source.custom || tar) && !want.level.empty() ? "_" + want.level + "_" + want.forecast : std::string{}) : std::string{}) + ((source.om.enabled || source.wrf.enabled) ? "_" + want.variable : std::string{}) + (source.id == "MRMS" ? "_v2" : "") + (source.wrf.enabled ? "_w2" : "") + (timeBand > 0 ? "_b" + std::to_string(timeBand) : std::string{}) + "_");
    // Open-Meteo's files are chunked: with a box only the chunks it touches are read, and what is kept is that part (named by the box, as the boxes cut by a server are)
    const bool omRegion = boxSet && source.om.enabled && source.om.gaussian <= 0;
    if (omRegion) {
        name += QString{"b%1_%2_%3_%4_"}.arg(static_cast<int>(box.west)).arg(static_cast<int>(box.south)).arg(static_cast<int>(box.east)).arg(static_cast<int>(box.north));
    }
    if (const double factor = source.valueScale ? source.valueScale(want) : 1.0; factor != 1.0) {   // (kept scaled: another scale is another entry, as in the indexed path)
        name += "x" + QString::number(factor, 'g', 8) + "_";
    }
    if (want.variable == "SNOD") {   // (kept before with 9999 m of snow over water, GfsGrid::noData: those entries are not served)
        name += "nd_";
    }
    if (!want.region.empty()) {   // a part of the world (GEOS-FP's OPeNDAP) is another entry than the whole of it
        name += "r" + QString::fromStdString(want.region) + "_";
    }
    name.replace(QRegularExpression{"[^A-Za-z0-9_.-]"}, "-");
    if (name.size() > 110) {
        name = name.left(80) + "_" + QString::number(qHash(name), 16) + "_";
    }
    const QString wholePath = tar ? config.cacheFolder + "/" + QString::fromStdString(source.id + "_" + run.id() + "_f" + pad(hour, 3)) + "_hour.grb2" : config.cacheFolder + "/" + name + "all.grb2";   // (a tar's hour is shared by all its fields)
    const QString statName = QString::fromStdString(want.stat.empty() ? "mean" : want.stat);
    const QString cachePath = config.cacheFolder + "/" + name + statName + ".gz4";
    QDir{}.mkpath(config.cacheFolder);
    constexpr int header = 4 + 4 + 8 + 8 + 8;
    {
        QFile cached{cachePath};
        if (cached.open(QIODevice::ReadOnly)) {
            const auto all = cached.readAll();
            GfsGrid::Grid g;
            if (all.size() > header) {
                std::memcpy(&g.columns, all.constData(), 4);
                std::memcpy(&g.rows, all.constData() + 4, 4);
                std::memcpy(&g.lon0, all.constData() + 8, 8);
                std::memcpy(&g.lat0, all.constData() + 16, 8);
                std::memcpy(&g.step, all.constData() + 24, 8);
                const auto floats = unpackValues(all.mid(header));
                if (g.columns > 0 && g.rows > 0 && floats.size() == static_cast<qsizetype>(g.columns) * g.rows * 4) {
                    g.values.resize(static_cast<size_t>(g.columns) * static_cast<size_t>(g.rows));
                    std::memcpy(g.values.data(), floats.constData(), static_cast<size_t>(floats.size()));
                    if (QFile named{cachePath + ".run"}; named.open(QIODevice::ReadOnly)) {   // the runs a loader made it from (Grid::run)
                        g.run = named.readAll().toStdString();
                    }
                    out = std::move(g);
                    return true;
                }
            }
        }
    }
    if (keptOnly) {
        error = notKept;
        return false;
    }
    if (source.wrf.enabled) {   // a WRF-format run on this computer: the variable (or what the definition makes it of) read with gdal, put on a latitude / longitude grid from XLAT / XLONG
        const auto runs = wrfRuns(source.wrf.folders);
        const auto * found = wrfFind(runs, run);
        if (found == nullptr || found->files.count(hour) == 0) {
            error = source.id + " has no file for " + run.id() + " f" + pad(hour, 3);
            return false;
        }
        const QString path = found->files.at(hour);
        int nx = 0, ny = 0, nb = 0;
        const auto read = [&] (const std::string& v, std::vector<float>& values) {
            int x = 0, y = 0, b = 0;
            if (!wrfRead(config.gdalBin, config.cacheFolder, path, QString::fromStdString(v), x, y, b, values, error)) {
                return false;
            }
            if (nx > 0 && (x != nx || y != ny)) {
                error = v + " is not on the grid of the others in " + path.toStdString();
                return false;
            }
            nx = x;
            ny = y;
            nb = b;
            return true;
        };
        // the grid's geometry is the run's, kept for the other fields of it
        static std::mutex gridMutex;
        static std::map<QString, std::shared_ptr<WrfGrid>> grids;
        std::shared_ptr<WrfGrid> remap;
        const auto gridKey = QFileInfo{path}.absolutePath() + "|" + QString::fromStdString(source.id);
        {
            const std::lock_guard lock{gridMutex};
            if (auto it = grids.find(gridKey); it != grids.end()) {
                remap = it->second;
            }
        }
        std::vector<float> field;
        const auto trim = [] (std::string s) {
            s.erase(0, s.find_first_not_of(' '));
            s.erase(s.find_last_not_of(' ') + 1);
            return s;
        };
        if (variable.compare(0, 6, "earth(") == 0 && variable.back() == ')') {   // grid-relative components turned to east and north with the grid's SINALPHA and COSALPHA (WRF's own)
            const auto inner = variable.substr(6, variable.size() - 7);
            const auto comma = inner.find(',');
            std::vector<float> u, v, sinA, cosA;
            std::string ignore;
            if (comma == std::string::npos || !read(trim(inner.substr(0, comma)), u) || !read(trim(inner.substr(comma + 1)), v)) {
                if (error.empty()) {
                    error = "earth(U,V) needs two variables";
                }
                return false;
            }
            const auto savedError = error;
            const bool rotated = read("SINALPHA", sinA) && read("COSALPHA", cosA);
            error = savedError;
            const bool wantU = want.variable == "UGRD";
            field.resize(u.size());
            for (size_t k = 0; k < u.size(); k++) {
                const float s = rotated ? sinA[k] : 0.0f, c = rotated ? cosA[k] : 1.0f;
                field[k] = wantU ? u[k] * c - v[k] * s : v[k] * c + u[k] * s;
            }
        } else if (variable == "slp()") {   // sea level pressure (Pa) from the surface pressure, the 2 m temperature and the terrain height: the hypsometric reduction with a mean lapse rate
            std::vector<float> psfc, t2, hgt;
            if (!read("PSFC", psfc) || !read("T2", t2) || !read("HGT", hgt)) {
                return false;
            }
            field.resize(psfc.size());
            for (size_t k = 0; k < psfc.size(); k++) {
                const double meanT = t2[k] + 0.0065 * hgt[k] / 2.0;
                field[k] = static_cast<float>(psfc[k] * std::exp(9.80665 * hgt[k] / (287.05 * meanT)));
            }
        } else if (variable.compare(0, 4, "max(") == 0 && variable.back() == ')') {   // the highest of the levels (the composite reflectivity of REFL_10CM)
            std::vector<float> all;
            if (!read(trim(variable.substr(4, variable.size() - 5)), all)) {
                return false;
            }
            const size_t cells = static_cast<size_t>(nx) * static_cast<size_t>(ny);
            field.assign(cells, -999.0f);
            for (int b = 0; b < nb; b++) {
                for (size_t k = 0; k < cells; k++) {
                    field[k] = std::max(field[k], all[static_cast<size_t>(b) * cells + k]);
                }
            }
            if (variable.find("REFL") != std::string::npos) {   // a reflectivity below 0 dBZ is clear air: the models' (WRF has -30 and less) and the radar's "no echo" are then the same 0
                for (auto& v : field) {
                    v = std::max(v, 0.0f);
                }
            }
        } else {   // one variable, or the sum of some (the rain: RAINNC+RAINC)
            std::vector<std::string> names;
            size_t from = 0;
            for (size_t plus = variable.find('+'); ; plus = variable.find('+', from)) {
                names.push_back(trim(variable.substr(from, plus == std::string::npos ? std::string::npos : plus - from)));
                if (plus == std::string::npos) {
                    break;
                }
                from = plus + 1;
            }
            for (const auto& name : names) {
                std::vector<float> one;
                if (!read(name, one)) {
                    return false;
                }
                one.resize(static_cast<size_t>(nx) * static_cast<size_t>(ny));   // the first level of a 3-D variable
                if (field.empty()) {
                    field = std::move(one);
                } else {
                    for (size_t k = 0; k < field.size(); k++) {
                        field[k] += one[k];
                    }
                }
            }
        }
        if (remap == nullptr) {
            std::vector<float> lat, lon;
            if (!read("XLAT", lat) || !read("XLONG", lon)) {
                return false;
            }
            lat.resize(static_cast<size_t>(nx) * static_cast<size_t>(ny));
            lon.resize(static_cast<size_t>(nx) * static_cast<size_t>(ny));
            auto made = std::make_shared<WrfGrid>();
            if (!made->build(lat, lon, nx, ny, error)) {
                return false;
            }
            const std::lock_guard lock{gridMutex};
            grids[gridKey] = made;
            remap = made;
        }
        auto g = remap->apply(field);
        const double factor = source.valueScale ? source.valueScale(want) : 1.0;
        const double offset = source.valueOffset ? source.valueOffset(want) : 0.0;
        for (auto& v : g.values) {
            v = static_cast<float>(v * factor + offset);
        }
        QByteArray store(header, '\0');
        std::memcpy(store.data(), &g.columns, 4);
        std::memcpy(store.data() + 4, &g.rows, 4);
        std::memcpy(store.data() + 8, &g.lon0, 8);
        std::memcpy(store.data() + 16, &g.lat0, 8);
        std::memcpy(store.data() + 24, &g.step, 8);
        store += packValues(g.values);
        QSaveFile keep{cachePath};
        if (keep.open(QIODevice::WriteOnly)) {
            keep.write(store);
            keep.commit();
        }
        out = std::move(g);
        return true;
    }
    if (source.om.enabled) {   // Open-Meteo's file: the variable is read by range, the grid made regular; kept like the others
        std::string url;
        for (const auto& candidate : urlsFor(run, hour, file)) {
            url = resolveUrl(candidate);
            if (!url.empty()) {
                break;
            }
        }
        if (url.empty() || !config.tail) {
            error = source.id + " has no file for " + run.id() + " f" + pad(hour, 3);
            return false;
        }
        OmFile::Io io;
        io.merge = 262144;
        io.max = 8u << 20;
        io.range = [this, &url] (uint64_t offset, uint64_t size, std::string& bytes) {
            if (size == 0) {
                bytes.clear();
                return true;
            }
            const auto got = config.bytes(url, static_cast<long long>(offset), static_cast<long long>(offset + size - 1));
            bytes.assign(got.constData(), static_cast<size_t>(got.size()));
            return static_cast<uint64_t>(got.size()) >= size;
        };
        io.tail = [this, &url] (uint64_t size, std::string& bytes) {
            const auto got = config.tail(url, static_cast<long long>(size));
            bytes.assign(got.constData(), static_cast<size_t>(got.size()));
            return static_cast<uint64_t>(got.size()) >= size;
        };
        OmFile om;
        if (!om.open(io, error)) {
            error = source.id + " " + run.id() + " f" + pad(hour, 3) + ": " + error;
            return false;
        }
        std::vector<float> values;
        std::string dimensionsOf = variable;   // (the variable whose dimensions say the grid)
        // the part of a regular grid that the box covers: the rows and columns from `first`, `count` of them (the file's first row is the southern one); the whole grid when there is no box, or the
        // grid is not one whose place is known, or the box is not inside it (a grid of 0 to 360 degrees east, say)
        double south = 0, west = 0, north = 0, east = 0;
        bool bounded = false;
        std::vector<uint64_t> first, count;
        const auto readField = [&] (const std::string& name, std::vector<float>& into) {
            const auto * v = om.variable(name);
            if (first.empty() && omRegion && v && v->dimensions.size() == 2 && v->dimensions[0] >= 2 && v->dimensions[1] >= 2 && omBounds(config, url, south, west, north, east)) {
                bounded = true;
                const double rows = static_cast<double>(v->dimensions[0]), columns = static_cast<double>(v->dimensions[1]);
                const double dy = (north - south) / (rows - 1), dx = (east - west) / (columns - 1);
                if (dy > 0 && dx > 0 && box.west >= west - dx && box.east <= east + dx) {
                    const double r0 = std::clamp(std::floor((box.south - south) / dy), 0.0, rows - 1), r1 = std::clamp(std::ceil((box.north - south) / dy), 0.0, rows - 1);
                    const double c0 = std::clamp(std::floor((box.west - west) / dx), 0.0, columns - 1), c1 = std::clamp(std::ceil((box.east - west) / dx), 0.0, columns - 1);
                    if (r1 - r0 >= 1 && c1 - c0 >= 1 && (r1 - r0 + 1) * (c1 - c0 + 1) < 0.8 * rows * columns) {   // (nearly all of it: the whole grid, which the other views share)
                        first = {static_cast<uint64_t>(r0), static_cast<uint64_t>(c0)};
                        count = {static_cast<uint64_t>(r1 - r0 + 1), static_cast<uint64_t>(c1 - c0 + 1)};
                        north = south + r1 * dy;
                        south += r0 * dy;
                        east = west + c1 * dx;
                        west += c0 * dx;
                    }
                }
            }
            return first.empty() ? om.readAll(name, into, error) : om.read(name, first, count, into, error);
        };
        if (const auto slash = variable.find('/'); slash != std::string::npos) {
            // a wind given as speed and direction (the UK Met Office's files): `speed/direction`; the want's component is made from them (the direction is where the wind comes from, in degrees)
            const auto speedName = variable.substr(0, slash), directionName = variable.substr(slash + 1);
            std::vector<float> speed, direction;
            if (!om.has(speedName) || !om.has(directionName)) {
                error = source.id + " has no " + variable + " in " + run.id() + " f" + pad(hour, 3);
                return false;
            }
            if (!readField(speedName, speed) || !readField(directionName, direction) || speed.size() != direction.size()) {
                return false;
            }
            const bool east = want.variable == "UGRD";
            values.resize(speed.size());
            for (size_t i = 0; i < speed.size(); i++) {
                const double radians = static_cast<double>(direction[i]) * 3.14159265358979323846 / 180.0;
                values[i] = static_cast<float>(-speed[i] * (east ? std::sin(radians) : std::cos(radians)));
            }
            dimensionsOf = speedName;
        } else {
            if (!om.has(variable)) {
                error = source.id + " has no " + variable + " in " + run.id() + " f" + pad(hour, 3);
                return false;
            }
            if (!readField(variable, values)) {
                return false;
            }
        }
        GfsGrid::Grid g;
        if (source.om.gaussian > 0) {
            if (!OmGrid::gaussianToRegular(values, source.om.gaussian, source.om.step, -180.0, -90.0, 180.0, 90.0, g, error)) {
                return false;
            }
        } else {   // a regular grid of the box the meta.json says, the first row at the south
            auto dims = om.variable(dimensionsOf)->dimensions;
            if (!count.empty()) {   // (the part read: its own rows, columns and corners)
                dims = count;
            }
            if (dims.size() != 2 || (!bounded && !omBounds(config, url, south, west, north, east))) {
                error = source.id + ": the grid of " + variable + " is not a regular one this program knows";
                return false;
            }
            const int rows = static_cast<int>(dims[0]), columns = static_cast<int>(dims[1]);
            const double dy = rows > 1 ? (north - south) / (rows - 1) : 0.0, dx = columns > 1 ? (east - west) / (columns - 1) : 0.0;
            if (rows < 2 || columns < 2) {
                error = source.id + ": the grid of " + variable + " is too small";
                return false;
            }
            const auto at = [&] (int r, int c) { return values[static_cast<size_t>(r) * static_cast<size_t>(columns) + static_cast<size_t>(c)]; };
            if (std::abs(dx - dy) <= 1e-6) {
                g.columns = columns;
                g.rows = rows;
                g.lon0 = west;
                g.lat0 = north;
                g.step = dx;
                g.values.resize(values.size());
                for (int r = 0; r < rows; r++) {   // the file's first row is the southern one; the charts' is the northern
                    std::copy_n(values.begin() + static_cast<std::ptrdiff_t>(rows - 1 - r) * columns, columns, g.values.begin() + static_cast<std::ptrdiff_t>(r) * columns);
                }
            } else {   // cells that are not square (the UK Met Office's 0.140625 by 0.09375 degrees): the charts' are, so bilinear onto the finer step
                const double step = std::min(dx, dy);
                g.columns = static_cast<int>(std::floor((east - west) / step + 1e-9)) + 1;
                g.rows = static_cast<int>(std::floor((north - south) / step + 1e-9)) + 1;
                g.lon0 = west;
                g.lat0 = north;
                g.step = step;
                g.values.assign(static_cast<size_t>(g.columns) * static_cast<size_t>(g.rows), std::nanf(""));
                for (int r = 0; r < g.rows; r++) {
                    const double y = (north - r * step - south) / dy;
                    const int r0 = std::clamp(static_cast<int>(std::floor(y)), 0, rows - 2);
                    const double wy = std::clamp(y - r0, 0.0, 1.0);
                    for (int c = 0; c < g.columns; c++) {
                        const double x = c * step / dx;
                        const int c0 = std::clamp(static_cast<int>(std::floor(x)), 0, columns - 2);
                        const double wx = std::clamp(x - c0, 0.0, 1.0);
                        const double a = at(r0, c0) * (1 - wx) + at(r0, c0 + 1) * wx, b = at(r0 + 1, c0) * (1 - wx) + at(r0 + 1, c0 + 1) * wx;
                        g.values[static_cast<size_t>(r) * static_cast<size_t>(g.columns) + static_cast<size_t>(c)] = static_cast<float>(a * (1 - wy) + b * wy);
                    }
                }
            }
        }
        const double factor = source.valueScale ? source.valueScale(want) : 1.0;
        const double offset = source.valueOffset ? source.valueOffset(want) : 0.0;
        for (auto& v : g.values) {
            v = static_cast<float>(v * factor + offset);
        }
        QByteArray store(header, '\0');
        std::memcpy(store.data(), &g.columns, 4);
        std::memcpy(store.data() + 4, &g.rows, 4);
        std::memcpy(store.data() + 8, &g.lon0, 8);
        std::memcpy(store.data() + 16, &g.lat0, 8);
        std::memcpy(store.data() + 24, &g.step, 8);
        store += packValues(g.values);
        QSaveFile keep{cachePath};
        if (keep.open(QIODevice::WriteOnly)) {
            keep.write(store);
            keep.commit();
        }
        out = std::move(g);
        return true;
    }
    static const bool noPartial = qEnvironmentVariableIsSet("WXQT_NO_PARTIAL");   // (a hook for testing: the server's part is not asked for, as when it is down)
    if (source.partial && !noPartial) {   // the part of the file that is wanted, from a server that gives it: kept like the others; when it cannot, the file is read as usual
        GfsGrid::Grid g;
        std::string why;
        if (source.partial(run, hour, file, variable, want.region, g, why) && !g.values.empty()) {
            const double factor = source.valueScale ? source.valueScale(want) : 1.0;
            const double offset = source.valueOffset ? source.valueOffset(want) : 0.0;
            for (auto& v : g.values) {
                v = static_cast<float>(v * factor + offset);
            }
            QByteArray store(header, '\0');
            std::memcpy(store.data(), &g.columns, 4);
            std::memcpy(store.data() + 4, &g.rows, 4);
            std::memcpy(store.data() + 8, &g.lon0, 8);
            std::memcpy(store.data() + 16, &g.lat0, 8);
            std::memcpy(store.data() + 24, &g.step, 8);
            store += packValues(g.values);
            QSaveFile keep{cachePath};
            if (keep.open(QIODevice::WriteOnly)) {
                keep.write(store);
                keep.commit();
            }
            out = std::move(g);
            return true;
        }
    }
    if (source.custom) {   // the registered loader makes the grid; it is kept like the others
        Loader loader;
        {
            const std::lock_guard lock{loaderMutex};
            const auto found = loaders().find(source.id);
            if (found != loaders().end()) {
                loader = found->second;
            }
        }
        if (!loader) {
            error = source.id + " is not available in this build";
            return false;
        }
        GfsGrid::Grid g;
        if (!loader(run, hour, want, g, error)) {
            return false;
        }
        QByteArray store(header, '\0');
        std::memcpy(store.data(), &g.columns, 4);
        std::memcpy(store.data() + 4, &g.rows, 4);
        std::memcpy(store.data() + 8, &g.lon0, 8);
        std::memcpy(store.data() + 16, &g.lat0, 8);
        std::memcpy(store.data() + 24, &g.step, 8);
        store += packValues(g.values);
        if (g.run.empty()) {
            QFile::remove(cachePath + ".run");
        } else if (QSaveFile named{cachePath + ".run"}; named.open(QIODevice::WriteOnly)) {   // before the field: a field that is there has its runs
            named.write(QByteArray::fromStdString(g.run));
            named.commit();
        }
        QSaveFile keep{cachePath};
        if (keep.open(QIODevice::WriteOnly)) {
            keep.write(store);
            keep.commit();
        }
        out = std::move(g);
        return true;
    }
    int band = timeBand > 0 ? timeBand : source.memberBand && !want.stat.empty() && want.stat != "spr" ? source.memberBand(want.stat) : 0;
    if (!want.stat.empty() && want.stat != "spr" && band <= 0) {
        error = source.id + " has no member " + want.stat;
        return false;
    }
    // the first place the field is: the kept file, or the first of the urls that answers
    QString input = wholePath;
    if (!source.netcdf && QFileInfo::exists(wholePath) && QFileInfo{wholePath}.size() >= 100) {
        // kept
    } else {
        std::string failed;
        bool have = false;
        for (const auto& candidate : urlsFor(run, hour, file)) {
            const auto url = resolveUrl(candidate);
            if (url.empty()) {
                failed = "not in the listing";
                continue;
            }
            if (tar) {   // the hour's file out of the tar: by range, unpacked once for all the fields of the hour
                std::string why;
                // read only as far as the field: the messages unpacked so far are asked whether they hold it (GDAL's band names, as below)
                const auto enough = [&] (const QString& part) {
                    std::string unused;
                    return GdalRaster::bandOf(QString::fromStdString(config.gdalBin), part, want.variable, want.level, unused) > 0;
                };
                QString used;
                if (!TarReader::extract(url, source.tarMember(run, hour), config.cacheFolder + "/" + QString::fromStdString(source.id + "_" + run.id()) + "_tar.txt", wholePath, "GRIB", why, enough, &used)) {
                    failed = why;
                    continue;
                }
                input = used;
                have = true;
                break;
            }
            if (source.netcdf) {
                const auto head = config.bytes(url, 0, 3);
                if (head.startsWith("CDF") || head.startsWith("\x89HDF")) {
                    // the name GDAL is handed is the url in quotes and the variable after it: neither may have a quote (it would end the name early) or be anything but a web address
                    if (url.find_first_of("\"'\\ ") != std::string::npos || variable.find_first_of("\"'\\") != std::string::npos || (url.rfind("https://", 0) != 0 && url.rfind("http://", 0) != 0)) {
                        failed = "the url or the variable's name has a character that is not allowed";
                        continue;
                    }
                    input = "NETCDF:\"/vsicurl/" + QString::fromStdString(url) + "\":" + QString::fromStdString(variable);
                    have = true;
                    break;
                }
                continue;
            }
            const auto bytes = config.bytes(url, 0, -1);
            if (bytes.size() < 100 || !bytes.startsWith("GRIB")) {
                continue;
            }
            QSaveFile f{wholePath};
            if (!f.open(QIODevice::WriteOnly) || f.write(bytes) != bytes.size() || !f.commit()) {
                error = "could not write " + wholePath.toStdString();
                return false;
            }
            have = true;
            break;
        }
        if (!have) {
            error = source.id + " does not have " + (variable.empty() ? file : variable) + " for " + run.id() + " f" + pad(hour, 3) + (failed.empty() ? "" : " (" + failed + ")");
            return false;
        }
    }
    if (source.unstructured.enabled && source.warp.enabled) {   // a field on a triangular grid (ICON): unpacked here (GDAL cannot read it) and put on the grid of the box by the nearest point
        QFile whole{wholePath};
        std::vector<float> decoded;
        Grib::Info info;
        std::string why;
        QByteArray bytes;
        if (whole.open(QIODevice::ReadOnly)) {
            bytes = whole.readAll();
        }
        if (bytes.size() < 100 || !Grib::decode(reinterpret_cast<const uint8_t *>(bytes.constData()), static_cast<size_t>(bytes.size()), decoded, info, why) || !info.unstructured) {
            error = source.id + ": the field of " + want.variable + " " + want.level + " could not be read" + (why.empty() ? std::string{} : " (" + why + ")");
            QFile::remove(wholePath);   // (a damaged file is fetched again)
            return false;
        }
        IconGrid::Coordinates places;
        if (!iconCoordinates(run, places, error) || places.lat.size() != decoded.size()) {
            if (error.empty()) {
                error = source.id + ": the grid has " + std::to_string(decoded.size()) + " points, its coordinate files " + std::to_string(places.lat.size());
            }
            return false;
        }
        const auto area = warpFor(run);
        const IconGrid::Box iconBox{area.west, area.south, area.east, area.north, area.step};
        const auto map = IconGrid::mapFor(source.id, places, iconBox, source.unstructured.reach);
        GfsGrid::Grid g;
        if (!IconGrid::toGrid(decoded, *map, iconBox, g)) {
            error = source.id + ": the grid could not be made";
            return false;
        }
        const bool kelvin = Grib::unstructuredUnits(info) == 1;
        const double factor = source.valueScale ? source.valueScale(want) : 1.0;
        const double offset = source.valueOffset ? source.valueOffset(want) : 0.0;
        for (auto& v : g.values) {
            if (std::isnan(v) || std::abs(v) > 1e19f || v == source.extraMissing || GfsGrid::noData(want.variable, v)) {
                v = std::nanf("");
                continue;
            }
            const double x = kelvin ? static_cast<double>(v) - 273.15 : static_cast<double>(v);
            v = static_cast<float>(x * factor + offset);
        }
        QByteArray store(header, '\0');
        std::memcpy(store.data(), &g.columns, 4);
        std::memcpy(store.data() + 4, &g.rows, 4);
        std::memcpy(store.data() + 8, &g.lon0, 8);
        std::memcpy(store.data() + 16, &g.lat0, 8);
        std::memcpy(store.data() + 24, &g.step, 8);
        store += packValues(g.values);
        QSaveFile keep{cachePath};
        if (keep.open(QIODevice::WriteOnly)) {
            keep.write(store);
            keep.commit();
        }
        out = std::move(g);
        return true;
    }
    const auto scratch = name + statName + "_" + QString::number(reinterpret_cast<quintptr>(QThread::currentThreadId()), 16) + "_" + QString::number(QDateTime::currentMSecsSinceEpoch(), 16);
    const auto rawPath = config.cacheFolder + "/" + scratch + ".raw";
    const auto hdrPath = config.cacheFolder + "/" + scratch + ".hdr";
    const auto cleanup = [&] {
        QFile::remove(rawPath);
        QFile::remove(hdrPath);
        QFile::remove(rawPath + ".aux.xml");
    };
    if (tar) {   // the band that has the field
        band = GdalRaster::bandOf(QString::fromStdString(config.gdalBin), input, want.variable, want.level, error);
        if (band <= 0) {
            error = source.id + ": " + error;
            return false;
        }
    }
    auto options = gdalOptions(warpFor(run), config.gdalBin, band);
    options.timeoutMs = 300000;
    if (source.netcdf) {   // by range: a few requests of a megabyte or so, not the file
        options.extra << "--config" << "CPL_VSIL_CURL_CHUNK_SIZE" << "2097152" << "--config" << "GDAL_HTTP_USERAGENT" << "wxqt";
    }
    if (source.netcdf && options.warp.enabled && input.contains("rrfs_d")) {   // SPC's RRFS fields are on a rotated pole: GDAL places them by their 2D latitude and longitude, not by the (index) coordinates
        options.extra << "-geoloc";
    }
    std::string message;
    // GDAL's NetCDF driver reads a NetCDF-4 file over the network (by range, "/vsicurl/") only where the system has Linux's userfaultfd (Windows and the Mac have not): there the whole file is
    // downloaded once (kept in the cache, shared by the fields of the hour) and read from the disk. Once that has been seen, the next fields go straight to the disk copy.
    static std::atomic<bool> netcdfNeedsFile{qEnvironmentVariableIsSet("WXQT_NETCDF_PIECES")};   // set: the variable is read as Windows would (a hook for testing on Linux)
    std::string tooBig;
    const auto localCopy = [&] (const std::string& whichUrl, QString& localInput) {
        // how big the file is (megabytes, about: the collections are known) against what the settings allow; a file over it is not downloaded
        // first the variable alone, by byte ranges (a few megabytes of the file, written as a small file); the whole file only if that cannot be done
        {
            const auto key = QCryptographicHash::hash(QByteArray::fromStdString(whichUrl + "|" + variable), QCryptographicHash::Sha1).toHex();
            const QString part = config.cacheFolder + "/ncv_" + QString::fromLatin1(key) + ".nc";
            if (!QFileInfo::exists(part) || QFileInfo{part}.size() < 100) {
                std::string why;
                const Hdf5Range::Fetch fetch = [&] (long long start, long long end) { return config.bytes(whichUrl, start, end); };
                if (!Hdf5Range::extract(fetch, variable, part, why, config.cacheFolder)) {
                    QFile::remove(part);
                }
            }
            if (QFileInfo::exists(part) && QFileInfo{part}.size() >= 100) {
                localInput = "NETCDF:\"" + part + "\":" + QString::fromStdString(variable);
                return true;
            }
        }
        const long long megabytes = whichUrl.find("tavg1_2d_slv_Nx") != std::string::npos ? 48 : whichUrl.find("tavg3_2d_aer_Nx") != std::string::npos ? 260 : whichUrl.find("sfcoa") != std::string::npos ? 520 : whichUrl.find("rrfs_d") != std::string::npos ? 3800 : 1000;
        const int allowed = Utility::readPrefInt("NETCDF_WHOLE_MAX_MB", 100);
        if (megabytes > allowed) {
            tooBig = "this NetCDF file (about " + std::to_string(megabytes) + " MB) can only be read whole on this system, and the limit is " + std::to_string(allowed) + " MB (Settings, GDAL, NetCDF files read whole)";
            return false;
        }
        static std::mutex downloading;
        std::lock_guard<std::mutex> lock{downloading};   // one download at a time: the fields of an hour want the same file
        const auto hash = QCryptographicHash::hash(QByteArray::fromStdString(whichUrl), QCryptographicHash::Sha1).toHex();
        const QString local = config.cacheFolder + "/nc_" + QString::fromLatin1(hash) + ".nc4";
        if (!QFileInfo::exists(local) || QFileInfo{local}.size() < 100) {
            const auto bytes = config.bytes(whichUrl, 0, -1);
            QSaveFile f{local};
            if (bytes.size() < 100 || !f.open(QIODevice::WriteOnly) || f.write(bytes) != bytes.size() || !f.commit()) {
                return false;
            }
        }
        localInput = "NETCDF:\"" + local + "\":" + QString::fromStdString(variable);
        return true;
    };
    static const QString remotePrefix = "NETCDF:\"/vsicurl/";   // (what the url is after in the name GDAL is handed, and the quote and the variable's name after it)
    const std::string ncUrl = source.netcdf && input.startsWith(remotePrefix) ? input.mid(remotePrefix.size(), input.lastIndexOf("\":") - remotePrefix.size()).toStdString() : std::string{};
    static const bool piecesOnly = qEnvironmentVariableIsSet("WXQT_NETCDF_PIECES");   // (the hook: as on Windows, the remote file itself is never handed to GDAL, so a failure of the pieces shows)
    bool remoteRefused = false;
    // SPC's hour files (520 MB, 3.8 GB) are slow to read through GDAL even where it can (one variable took two minutes, and a chart of several ran past the five minute limit): the variable alone,
    // by byte ranges, first on every system (seconds)
    const bool spcFile = ncUrl.find("/spc_post.") != std::string::npos;
    if (!ncUrl.empty() && (netcdfNeedsFile || spcFile)) {
        remoteRefused = !localCopy(ncUrl, input) && piecesOnly;
    }
    bool translated = false;
    if (remoteRefused) {
        message = "the variable could not be read in pieces, nor the file whole (" + ncUrl + ")";
    } else {
        translated = GdalRaster::translate(input, config.cacheFolder + "/" + scratch, options, message);
    }
    if (!translated && !ncUrl.empty() && message.find("userfaultfd") != std::string::npos) {
        netcdfNeedsFile = true;
        QString local;
        if (localCopy(ncUrl, local)) {
            message.clear();
            translated = GdalRaster::translate(local, config.cacheFolder + "/" + scratch, options, message);
        }
    }
    if (!translated) {
        error = tooBig.empty() ? "gdal failed on " + want.variable + " " + want.level + ": " + message : tooBig;
        cleanup();
        return false;
    }
    GfsGrid::Grid g;
    int bands = 0;
    std::vector<float> all;
    const bool read = GdalRaster::readEnvi(rawPath, hdrPath, g, bands, all, error);
    cleanup();
    if (!read) {
        return false;
    }
    const size_t cells = static_cast<size_t>(g.columns) * static_cast<size_t>(g.rows);
    g.values.assign(cells, std::nanf(""));
    const double factor = source.valueScale ? source.valueScale(want) : 1.0;
    const double offset = source.valueOffset ? source.valueOffset(want) : 0.0;
    for (size_t i = 0; i < cells; i++) {
        double sum = 0.0, square = 0.0;
        int n = 0;
        for (int b = 0; b < bands; b++) {
            const float v = all[static_cast<size_t>(b) * cells + i];
            if (std::abs(v) < 1e19f && v == v && v != source.extraMissing && !GfsGrid::noData(want.variable, v) && !(source.warp.enabled && v < -9998.5f)) {
                sum += v;
                square += static_cast<double>(v) * v;
                n++;
            }
        }
        if (n == 0) {
            continue;
        }
        const double mean = sum / n;
        const double value = want.stat == "spr" ? std::sqrt(std::max(0.0, square / n - mean * mean)) : mean;
        g.values[i] = static_cast<float>(value * factor + (want.stat == "spr" ? 0.0 : offset));
    }
    QByteArray store(header, '\0');
    std::memcpy(store.data(), &g.columns, 4);
    std::memcpy(store.data() + 4, &g.rows, 4);
    std::memcpy(store.data() + 8, &g.lon0, 8);
    std::memcpy(store.data() + 16, &g.lat0, 8);
    std::memcpy(store.data() + 24, &g.step, 8);
    store += packValues(g.values);
    QSaveFile keep{cachePath};
    if (keep.open(QIODevice::WriteOnly)) {
        keep.write(store);
        keep.commit();
    }
    out = std::move(g);
    return true;
}

void GfsData::setLoader(const std::string& sourceId, Loader loader) {
    const std::lock_guard lock{loaderMutex};
    loaders()[sourceId] = std::move(loader);
}

bool GfsData::check(const Run& run, const std::vector<Need>& needs, std::string& detail) const {
    if (runRelative(needs)) {
        return check(run, resolvedNeeds(run, needs), detail);
    }
    if (source.wrf.enabled) {
        const auto runs = wrfRuns(source.wrf.folders);
        const auto * found = wrfFind(runs, run);
        if (found == nullptr) {
            detail = "no run of " + run.id() + " in the folders";
            return false;
        }
        for (const auto& need : needs) {
            if (found->files.count(need.hour) == 0) {
                detail = "no file for hour " + std::to_string(need.hour);
                return false;
            }
        }
        detail = std::to_string(found->files.size()) + " files found";
        return true;
    }
    if (needs.empty()) {
        detail = "no chart to check";
        return false;
    }
    if (!source.forecastText.empty() && std::any_of(needs.begin(), needs.end(), [] (const Need& n) { return n.want.forecast.empty(); })) {   // the hour is a record of the file, not a file
        auto fixed = needs;
        for (auto& n : fixed) {
            if (n.want.forecast.empty()) {
                n.want.forecast = source.forecastText;
                for (const auto& [mark, value] : {std::pair<std::string, int>{"{hour-1}", n.hour - 1}, {"{hour}", n.hour}}) {   // ("{hour-1}": the hour before, for an hour's mean "0-1 hour ave fcst")
                    if (const auto at = n.want.forecast.find(mark); at != std::string::npos) {
                        n.want.forecast.replace(at, mark.size(), std::to_string(value));
                    }
                }
            }
        }
        return check(run, fixed, detail);
    }

    if (source.custom) {
        const std::lock_guard lock{loaderMutex};
        const bool have = loaders().count(source.id) > 0;
        detail = have ? "store found (arrays not checked)" : "no reader registered in this build";
        return have;
    }
    std::set<std::pair<int, std::string>> files;
    for (const auto& need : needs) {
        files.insert({need.hour, fileFor(need.want)});
    }
    if (source.wholeFile) {
        for (const auto& [hour, file] : files) {
            bool there = false;
            for (const auto& candidate : urlsFor(run, hour, file)) {
                const auto url = resolveUrl(candidate);
                if (url.empty()) {
                    continue;
                }
                const auto head = config.bytes(url, 0, 3);
                if (head.startsWith("GRIB") || head.startsWith("CDF") || head.startsWith("\x89HDF") || head.startsWith("OM") || (source.tarMember && head.startsWith("./"))) {   // (a tar: its first entry is "./<run>/")
                    there = true;
                    break;
                }
            }
            if (!there) {
                detail = "f" + pad(hour, 3) + (file.empty() ? "" : " " + file) + " is not there";
                return false;
            }
        }
        detail = source.netcdf ? "files found (variables not checked)" : "files found";
        return true;
    }
    for (const auto& [hour, file] : files) {
        const auto bytes = config.bytes(indexUrl(run, hour, file), 0, -1).toStdString();
        Want first;
        for (const auto& need : needs) {
            if (need.hour == hour && fileFor(need.want) == file) {
                first = need.want;
                break;
            }
        }
        const auto index = source.parseIndex ? source.parseIndex(bytes, first) : GfsGrid::parseIdx(bytes);
        if (index.empty()) {
            detail = "no index for f" + pad(hour, 3) + (file.empty() ? "" : " (" + file + ")");
            return false;
        }
        for (const auto& need : needs) {
            if (need.hour != hour || fileFor(need.want) != file || (hour == 0 && !need.want.forecast.empty())) {
                continue;
            }
            const auto& w = need.want;
            if (!GfsGrid::find(index, w.variable, w.level, w.forecast, w.detail.empty() ? source.defaultDetail : w.detail, source.matchRunTime ? run.id() : std::string{})) {
                detail = "no " + w.variable + " " + w.level + (w.forecast.empty() ? "" : " (" + w.forecast + ")") + " in f" + pad(hour, 3);
                return false;
            }
        }
    }
    detail = "index lists the chart's fields";
    return true;
}

GfsData::Inventory GfsData::inventory(const Run& run, const std::vector<Need>& needs) const {
    if (runRelative(needs)) {
        return inventory(run, resolvedNeeds(run, needs));
    }
    Inventory out;
    if (needs.empty()) {
        out.note = "no chart asks for anything";
        return out;
    }
    if (source.custom || source.wrf.enabled || source.tarMember) {
        out.note = source.custom ? "a Zarr store: its arrays are not listed by this check" : source.tarMember ? "a tar of files: not listed by this check" : "local runs";
        return out;
    }
    std::set<std::pair<int, std::string>> files;
    for (const auto& need : needs) {
        files.insert({need.hour, fileFor(need.want)});
    }
    // a want is found when ANY hour's file lists it (an accumulation is not in hour 0, the first hour may have no file at all): by variable, level, detail and file, the forecast text left out
    std::map<std::string, std::pair<InventoryField, int>> wanted;   // key -> the field, 1 found / 0 not listed / -1 its files could not be read
    const auto wantKey = [this] (const Want& w) { return w.variable + "|" + w.level + "|" + (w.detail.empty() ? source.defaultDetail : w.detail) + "|" + fileFor(w); };
    for (const auto& need : needs) {
        const auto key = wantKey(need.want);
        if (wanted.count(key) == 0) {
            wanted[key] = {{need.want.variable, need.want.level, need.want.detail, fileFor(need.want)}, -1};
        }
    }
    std::set<std::string> askedPlain, askedDetailed, seenNot;
    for (const auto& need : needs) {
        askedPlain.insert(need.want.variable + "|" + need.want.level);
        askedDetailed.insert(need.want.variable + "|" + need.want.level + "|" + (need.want.detail.empty() ? source.defaultDetail : need.want.detail));
    }
    int read = 0, unreadable = 0;
    for (const auto& [hour, file] : files) {
        if (source.om.enabled) {   // an Open-Meteo file: its variables are the children of the file's root, read by range (the same few requests a field read starts with)
            std::string url;
            for (const auto& candidate : urlsFor(run, hour, file)) {
                url = resolveUrl(candidate);
                if (!url.empty()) {
                    break;
                }
            }
            if (url.empty() || !config.tail) {
                unreadable++;
                continue;
            }
            OmFile::Io io;
            io.merge = 262144;
            io.max = 8u << 20;
            io.range = [this, &url] (uint64_t offset, uint64_t size, std::string& bytes) {
                if (size == 0) {
                    bytes.clear();
                    return true;
                }
                const auto got = config.bytes(url, static_cast<long long>(offset), static_cast<long long>(offset + size - 1));
                bytes.assign(got.constData(), static_cast<size_t>(got.size()));
                return static_cast<uint64_t>(got.size()) >= size;
            };
            io.tail = [this, &url] (uint64_t size, std::string& bytes) {
                const auto got = config.tail(url, static_cast<long long>(size));
                bytes.assign(got.constData(), static_cast<size_t>(got.size()));
                return static_cast<uint64_t>(got.size()) >= size;
            };
            OmFile om;
            std::string why;
            if (!om.open(io, why)) {
                unreadable++;
                continue;
            }
            read++;
            std::set<std::string> usedNames;
            for (const auto& need : needs) {
                if (need.hour != hour || fileFor(need.want) != file) {
                    continue;
                }
                // the file's name for it; a wind given as speed and direction ("wind_speed_10m/wind_direction_10m") needs both
                const auto name = source.variableOf ? source.variableOf(need.want) : need.want.variable;
                bool all = !name.empty();
                for (const auto& piece : QString::fromStdString(name).split('/', Qt::SkipEmptyParts)) {
                    const auto part = piece.toStdString();
                    usedNames.insert(part);
                    all = all && om.has(part);
                }
                auto& entry = wanted[wantKey(need.want)];
                entry.second = all ? 1 : std::max(entry.second, 0);
            }
            for (const auto& listedName : om.names()) {
                if (usedNames.count(listedName) == 0 && seenNot.insert(file + "|" + listedName).second) {
                    out.notCataloged.push_back({listedName, "", "", file});
                }
            }
            continue;
        }
        if (source.wholeFile && source.netcdf) {   // a NetCDF file: the names of its variables, by GDAL (the subdatasets)
            std::string url;
            for (const auto& candidate : urlsFor(run, hour, file)) {
                url = resolveUrl(candidate);
                if (!url.empty() && config.bytes(url, 0, 3).size() == 4) {
                    break;
                }
                url.clear();
            }
            if (url.empty() || url.find_first_of("\"'\\ ") != std::string::npos) {
                unreadable++;
                continue;
            }
            QProcess info;
            info.start(QString::fromStdString(config.gdalBin) + "/gdalinfo", {"--config", "GDAL_HTTP_USERAGENT", "wxqt", "--config", "CPL_VSIL_CURL_CHUNK_SIZE", "2097152", QString::fromStdString("/vsicurl/" + url)});
            if (!info.waitForFinished(120000)) {
                info.kill();
                unreadable++;
                continue;
            }
            std::set<std::string> listed;
            for (const auto& line : QString::fromUtf8(info.readAllStandardOutput()).split('\n')) {
                if (line.contains("SUBDATASET_") && line.indexOf("_NAME=NETCDF:") >= 0) {
                    listed.insert(line.section("\":", -1).trimmed().toStdString());
                }
            }
            if (listed.empty()) {
                unreadable++;
                continue;
            }
            read++;
            std::set<std::string> usedNames;
            for (const auto& need : needs) {
                if (need.hour != hour || fileFor(need.want) != file) {
                    continue;
                }
                const auto name = source.variableOf ? source.variableOf(need.want) : need.want.variable;
                usedNames.insert(name);
                auto& entry = wanted[wantKey(need.want)];
                entry.second = listed.count(name) ? 1 : std::max(entry.second, 0);
            }
            for (const auto& name : listed) {
                if (usedNames.count(name) == 0 && seenNot.insert(file + "|" + name).second) {
                    out.notCataloged.push_back({name, "", "", file});
                }
            }
            continue;
        }
        if (source.wholeFile) {
            out.note = "a file with no index: its records are not listed by this check";
            return out;
        }
        const auto bytes = config.bytes(indexUrl(run, hour, file), 0, -1).toStdString();
        Want first;
        for (const auto& need : needs) {
            if (need.hour == hour && fileFor(need.want) == file) {
                first = need.want;
                break;
            }
        }
        const auto index = source.parseIndex ? source.parseIndex(bytes, first) : GfsGrid::parseIdx(bytes);
        if (index.empty()) {
            unreadable++;   // (a model with no file at the first hour: the wants of that hour are looked for at the next)
            continue;
        }
        read++;
        for (const auto& need : needs) {
            if (need.hour != hour || fileFor(need.want) != file) {
                continue;
            }
            const auto& w = need.want;
            const bool there = GfsGrid::find(index, w.variable, w.level, w.forecast, w.detail.empty() ? source.defaultDetail : w.detail, source.matchRunTime ? run.id() : std::string{}) != nullptr;
            auto& entry = wanted[wantKey(w)];
            entry.second = there ? 1 : std::max(entry.second, 0);
        }
        for (const auto& record : index) {
            const auto plain = record.variable + "|" + record.level;
            const auto detailed = plain + "|" + record.detail;
            if (askedPlain.count(plain) || askedDetailed.count(detailed) || !seenNot.insert(file + "|" + detailed).second) {
                continue;
            }
            out.notCataloged.push_back({record.variable, record.level, record.detail, file});
        }
    }
    if (read == 0) {
        out.note = unreadable > 0 ? "no index or variable list could be read for any file the charts use" : "nothing to read";
        return out;
    }
    for (const auto& [key, entry] : wanted) {
        if (entry.second == 1) {
            out.found.push_back(entry.first);
        } else if (entry.second == 0) {
            out.gone.push_back(entry.first);
        }
    }
    out.checked = true;
    if (unreadable > 0) {
        out.note = std::to_string(unreadable) + " file(s) could not be read (those fields are neither found nor gone)";
    }
    return out;
}

QString GfsData::partialGrib(const Run& run, int hour, const std::string& file) const {
    // the messages kept for this run, hour and file, joined (a GRIB file is only messages one after the other): made when asked, from whatever has been downloaded, in any session
    QString prefix = QString::fromStdString(source.id + "_" + run.id() + "_f" + pad(hour, 3) + "_" + file + "_");
    prefix.replace(QRegularExpression{"[^A-Za-z0-9_.-]"}, "-");
    const QDir dir{config.cacheFolder};
    const auto parts = dir.entryInfoList({prefix + "*.grb2"}, QDir::Files, QDir::Name);
    if (parts.isEmpty()) {
        return {};
    }
    const std::lock_guard lock{partialMutex};
    const auto path = config.cacheFolder + "/" + prefix + "joined.partial";   // the pruning removes these: they are made to be read once
    QSaveFile joined{path};
    if (!joined.open(QIODevice::WriteOnly)) {
        return {};
    }
    for (const auto& part : parts) {
        QFile in{part.absoluteFilePath()};
        if (in.open(QIODevice::ReadOnly)) {
            joined.write(in.readAll());
        }
    }
    return joined.commit() ? path : QString{};
}

bool GfsData::load(const Run& run, int hour, const std::vector<Want>& wants, std::map<std::string, GfsGrid::Grid>& out, std::string& error) const {
    std::vector<Need> needs;
    for (const auto& w : wants) {
        needs.push_back({hour, w});
    }
    return load(run, needs, out, error);
}

namespace {
    // run job(0) ... job(count - 1) on at most `limit` threads (a fetch of every member at once would be dozens of connections and decoders together)
    void runLimited(size_t count, int limit, const std::function<void(size_t)>& job) {
        std::atomic<size_t> next{0};
        const int priority = NetPriority::current;   // the requests made on these threads go with the priority and the owner of the caller
        const void * who = NetPriority::owner;
        const size_t workers = std::min<size_t>(static_cast<size_t>(std::max(limit, 1)), count);
        std::vector<std::future<void>> running;
        for (size_t w = 0; w < workers; w++) {
            running.push_back(std::async(std::launch::async, [&] {
                const NetPriority::Carry carry{priority, who};
                for (size_t i = next++; i < count; i = next++) {
                    job(i);
                }
            }));
        }
        for (auto& r : running) {
            r.get();
        }
    }

    // the fields kept on disk read first on every core (no network: `limit` is only for the server's sake), then the rest `limit` at a time; `job` says whether field i is done (false: it was
    // not kept, and it goes to the second pass)
    void keptFirst(size_t count, int limit, const std::function<bool(size_t)>& job) {
        std::vector<char> done(count, 0);
        const int cores = std::max(2, static_cast<int>(std::thread::hardware_concurrency()));
        runLimited(count, std::min(cores, 16), [&] (size_t i) {
            keptOnly = true;
            done[i] = job(i) ? 1 : 0;
            keptOnly = false;
        });
        std::vector<size_t> left;
        for (size_t i = 0; i < count; i++) {
            if (done[i] == 0) {
                left.push_back(i);
            }
        }
        runLimited(left.size(), limit, [&] (size_t k) {
            job(left[k]);
        });
    }
}

namespace {
    std::mutex indexMutex;
    std::map<std::string, std::pair<std::chrono::steady_clock::time_point, std::vector<GfsGrid::IdxRecord>>> indexCache;
    std::map<std::string, std::chrono::steady_clock::time_point> indexMissing;
}

namespace {
    // the short name GDAL gives a band's level ("500-ISBL"), from the index's way of writing it ("500 mb"); "" for a level not known (that field goes the usual way)
    std::string bandLevel(const std::string& level) {
        if (level.size() > 3 && level.compare(level.size() - 3, 3, " mb") == 0 && std::all_of(level.begin(), level.end() - 3, [] (unsigned char ch) { return std::isdigit(ch); })) {
            return level.substr(0, level.size() - 3) + "-ISBL";
        }
        if (level == "2 m above ground") return "2-HTGL";
        if (level == "10 m above ground") return "10-HTGL";
        if (level == "mean sea level") return "0-MSL";
        if (level == "surface") return "0-SFC";
        return {};
    }

    bool readCachedGrid(const QString& path, GfsGrid::Grid& g) {
        constexpr int header = 4 + 4 + 8 + 8 + 8;
        QFile file{path};
        if (!file.open(QIODevice::ReadOnly)) {
            return false;
        }
        const auto all = file.readAll();
        if (all.size() <= header) {
            return false;
        }
        std::memcpy(&g.columns, all.constData(), 4);
        std::memcpy(&g.rows, all.constData() + 4, 4);
        std::memcpy(&g.lon0, all.constData() + 8, 8);
        std::memcpy(&g.lat0, all.constData() + 16, 8);
        std::memcpy(&g.step, all.constData() + 24, 8);
        const auto floats = unpackValues(all.mid(header));
        if (g.columns <= 0 || g.rows <= 0 || floats.size() != static_cast<qsizetype>(g.columns) * g.rows * 4) {
            return false;
        }
        g.values.resize(static_cast<size_t>(g.columns) * static_cast<size_t>(g.rows));
        std::memcpy(g.values.data(), floats.constData(), static_cast<size_t>(floats.size()));
        return true;
    }

    void writeCachedGrid(const QString& path, const GfsGrid::Grid& g) {
        constexpr int header = 4 + 4 + 8 + 8 + 8;
        QByteArray store(header, '\0');
        std::memcpy(store.data(), &g.columns, 4);
        std::memcpy(store.data() + 4, &g.rows, 4);
        std::memcpy(store.data() + 8, &g.lon0, 8);
        std::memcpy(store.data() + 16, &g.lat0, 8);
        std::memcpy(store.data() + 24, &g.step, 8);
        store += packValues(g.values);
        QSaveFile keep{path};
        if (keep.open(QIODevice::WriteOnly)) {
            keep.write(store);
            keep.commit();
        }
    }
}

// The fields of one forecast hour from a box request. Every field must be one that can be named to the server (an instantaneous field, or a total since the start of the run, at a level GDAL
// names the same way); the file that comes back holds the messages of every variable x level asked for, and each field is picked out by its variable and level. A total is told from the
// shorter period's amount of the same name and level (the file holds both) by where its period begins: at the run's own time. false: the caller goes the usual way for all of them.
namespace {
    // a server that cuts boxes and is in trouble (its failures come after waits and tries) is left alone for a while: every chart would wait it out again before it fetched the whole fields
    std::mutex boxMutex;
    std::map<std::string, std::chrono::steady_clock::time_point> boxPausedUntil;   // by model
    constexpr auto boxSlowFailure = std::chrono::seconds(2);                        // (a file that is not there is said at once: no reason to stop asking)
    constexpr auto boxPause = std::chrono::minutes(2);
}

bool GfsData::loadBox(const Run& run, const std::vector<Need>& needs, std::map<std::string, GfsGrid::Grid>& out) const {
    if (runRelative(needs)) {
        return loadBox(run, resolvedNeeds(run, needs), out);
    }
    if (!boxEnabled || needs.empty()) {
        return false;
    }
    std::map<int, std::vector<const Need *>> byHour;
    for (const auto& need : needs) {
        if ((!need.want.forecast.empty() && need.want.forecast != "0-*") || !need.want.detail.empty() || !need.want.stat.empty() || bandLevel(need.want.level).empty() || fileFor(need.want).size() > 0) {
            return false;   // another period, a statistic, a level GDAL names otherwise: not for the box
        }
        byHour[need.hour].push_back(&need);
    }
    const QString boxTag = QString{"_b%1_%2_%3_%4"}.arg(static_cast<int>(box.west)).arg(static_cast<int>(box.south)).arg(static_cast<int>(box.east)).arg(static_cast<int>(box.north));
    const auto cachePath = [&] (const Need& need) {
        QString name = QString::fromStdString(source.id + "_" + run.id() + "_f" + pad(need.hour, 3) + "__" + need.want.variable + "_" + need.want.level + "___p") + boxTag;
        if (!need.want.forecast.empty()) {
            name += "_total";
        }
        if (need.want.variable == "SNOD") {   // (as in one(): the entries kept with 9999 m over water are not served)
            name += "_nd";
        }
        if (const double factor = source.valueScale ? source.valueScale(need.want) : 1.0; factor != 1.0) {   // (kept scaled: another scale is another entry)
            name += "_x" + QString::number(factor, 'g', 8);
        }
        name.replace(QRegularExpression{"[^A-Za-z0-9_.-]"}, "-");
        return config.cacheFolder + "/" + name + ".gz4";
    };
    std::vector<std::pair<int, std::vector<const Need *>>> hours(byHour.begin(), byHour.end());
    std::vector<std::map<std::string, GfsGrid::Grid>> parts(hours.size());
    std::vector<bool> ok(hours.size(), true);
    runLimited(hours.size(), std::min(source.maxParallel, 4), [&] (size_t i) {
        const int hour = hours[i].first;
        std::vector<const Need *> missing;
        for (const auto * need : hours[i].second) {
            GfsGrid::Grid g;
            if (readCachedGrid(cachePath(*need), g)) {
                parts[i][need->want.key] = std::move(g);
            } else {
                missing.push_back(need);
            }
        }
        if (missing.empty()) {
            return;
        }
        std::vector<std::string> variables, levels;
        for (const auto * need : missing) {
            if (std::find(variables.begin(), variables.end(), need->want.variable) == variables.end()) {
                variables.push_back(need->want.variable);
            }
            if (std::find(levels.begin(), levels.end(), need->want.level) == levels.end()) {
                levels.push_back(need->want.level);
            }
        }
        const auto asked = std::chrono::steady_clock::now();
        {
            const std::lock_guard lock{boxMutex};
            if (const auto paused = boxPausedUntil.find(source.id); paused != boxPausedUntil.end() && asked < paused->second) {
                ok[i] = false;
                return;
            }
        }
        const auto bytes = config.bytes(source.subsetUrl(run, hour, variables, levels, box), 0, -1);
        if (bytes.size() < 100 || !bytes.startsWith("GRIB")) {
            if (const auto now = std::chrono::steady_clock::now(); now - asked > boxSlowFailure) {
                const std::lock_guard lock{boxMutex};
                boxPausedUntil[source.id] = now + boxPause;
            }
            ok[i] = false;   // the server said no (a busy server, a run it does not hold any more)
            return;
        }
        const QString base = config.cacheFolder + "/box_" + QString::fromStdString(run.id()) + "_f" + QString::number(hour) + "_" + QString::number(reinterpret_cast<quintptr>(&hours[i]), 16) + "_" +
            QString::number(QDateTime::currentMSecsSinceEpoch(), 16);
        const QString gribPath = base + ".grb2";
        {
            QFile f{gribPath};
            if (!f.open(QIODevice::WriteOnly) || f.write(bytes) != bytes.size()) {
                ok[i] = false;
                return;
            }
        }
        // which band is which: GDAL names each message's variable and level
        QProcess info;
        info.start(QString::fromStdString(config.gdalBin) + "/gdalinfo", {"-json", gribPath});
        info.waitForFinished(60000);
        std::map<std::string, int> plain, totalOf;   // "HGT 500-ISBL" -> band number; totalOf: the totals since the run's time, "APCP 0-SFC" (GDAL calls them APCP06, APCP48...)
        const auto document = QJsonDocument::fromJson(info.readAllStandardOutput());
        for (const auto& b : document.object().value("bands").toArray()) {
            const auto metadata = b.toObject().value("metadata").toObject().value("").toObject();
            const auto key = metadata.value("GRIB_ELEMENT").toString().toStdString() + " " + metadata.value("GRIB_SHORT_NAME").toString().toStdString();
            if (!plain.count(key)) {
                plain[key] = b.toObject().value("band").toInt();
            }
            auto element = metadata.value("GRIB_ELEMENT").toString();
            int digits = 0;
            while (!element.isEmpty() && element.back().isDigit()) {
                element.chop(1);
                digits++;
            }
            if (digits > 0 && metadata.value("GRIB_FORECAST_SECONDS").toVariant().toString().section(' ', 0, 0) == "0") {   // (a period's amount: it "forecasts" from where the period begins)
                totalOf[element.toStdString() + " " + metadata.value("GRIB_SHORT_NAME").toString().toStdString()] = b.toObject().value("band").toInt();
            }
        }
        for (const auto * need : missing) {
            // (GDAL names a pressure level in hPa or in Pa, by its version: "500-ISBL" or "50000-ISBL")
            const auto& bandOf = need->want.forecast.empty() ? plain : totalOf;
            auto found = bandOf.find(need->want.variable + " " + bandLevel(need->want.level));
            if (found == bandOf.end() && bandLevel(need->want.level).size() > 5 && bandLevel(need->want.level).compare(bandLevel(need->want.level).size() - 5, 5, "-ISBL") == 0) {
                found = bandOf.find(need->want.variable + " " + std::to_string(std::atoi(bandLevel(need->want.level).c_str()) * 100) + "-ISBL");
            }
            if (found == bandOf.end()) {
                ok[i] = false;
                break;
            }
            GfsGrid::Grid g;
            int bands = 0;
            std::vector<float> values;
            std::string why;
            GdalRaster::Options options;
            options.gdalBin = QString::fromStdString(config.gdalBin);
            options.band = found->second;
            options.timeoutMs = 120000;
            if (!GdalRaster::read(gribPath, base + "_" + QString::number(found->second), options, g, bands, values, why) || bands != 1) {
                ok[i] = false;
                break;
            }
            g.values = std::move(values);
            for (auto& v : g.values) {
                if (std::abs(v) > 1e19f || GfsGrid::noData(need->want.variable, v)) {
                    v = std::nanf("");
                }
            }
            writeCachedGrid(cachePath(*need), g);
            parts[i][need->want.key] = std::move(g);
        }
        QFile::remove(gribPath);
    });
    for (size_t i = 0; i < hours.size(); i++) {
        if (!ok[i]) {
            return false;
        }
    }
    for (auto& part : parts) {
        for (auto& [key, grid] : part) {
            out[key] = std::move(grid);
        }
    }
    return true;
}

namespace {
    struct Result {
        GfsGrid::Grid grid;
        std::string error;
        bool ok{false};
        bool absent{false};
    };
}

bool GfsData::loadFields(const Run& run, const std::vector<Need>& needs, std::map<std::string, GfsGrid::Grid>& out, std::string& error) const {
    if (runRelative(needs)) {
        return loadFields(run, resolvedNeeds(run, needs), out, error);
    }
    if (!source.forecastText.empty() && std::any_of(needs.begin(), needs.end(), [] (const Need& n) { return n.want.forecast.empty(); })) {   // the hour is a record of the file, not a file
        auto fixed = needs;
        for (auto& n : fixed) {
            if (n.want.forecast.empty()) {
                n.want.forecast = source.forecastText;
                for (const auto& [mark, value] : {std::pair<std::string, int>{"{hour-1}", n.hour - 1}, {"{hour}", n.hour}}) {   // ("{hour-1}": the hour before, for an hour's mean "0-1 hour ave fcst")
                    if (const auto at = n.want.forecast.find(mark); at != std::string::npos) {
                        n.want.forecast.replace(at, mark.size(), std::to_string(value));
                    }
                }
            }
        }
        return loadFields(run, fixed, out, error);
    }
    if (boxEnabled) {   // a box of the fields when they can all be had that way: a few per cent of the download
        std::map<std::string, GfsGrid::Grid> boxed;
        if (loadBox(run, needs, boxed)) {
            for (auto& [key, grid] : boxed) {
                out[key] = std::move(grid);
            }
            return true;
        }
    }
    // one index per forecast hour and file involved: fetched together (they do not depend on each other), a few at a time
    // (an index that depends on the member, ECMWF's, is one for each member asked for)
    using IndexKey = std::tuple<int, std::string, std::string>;
    const auto keyOf = [this] (const Need& need) { return IndexKey{need.hour, fileFor(need.want), source.parseIndex ? need.want.stat : std::string{}}; };
    std::vector<IndexKey> keys;
    for (const auto& need : needs) {
        const auto key = keyOf(need);
        if (std::find(keys.begin(), keys.end(), key) == keys.end()) {
            keys.push_back(key);
        }
    }
    std::vector<Want> wantsOf(keys.size());   // a want of each index: the member to read
    for (size_t i = 0; i < keys.size(); i++) {
        for (const auto& need : needs) {
            if (keyOf(need) == keys[i]) {
                wantsOf[i] = need.want;
                break;
            }
        }
    }
    if (source.wholeFile) {   // no index to read: each want is a file of its own, and the file holds the members
        std::vector<Result> whole(needs.size());
        keptFirst(needs.size(), source.maxParallel, [&] (size_t i) {
            whole[i].error.clear();
            whole[i].ok = oneWhole(run, needs[i].hour, fileFor(needs[i].want), needs[i].want, whole[i].grid, whole[i].error);
            return whole[i].ok || whole[i].error != notKept;
        });
        bool every = true;
        for (size_t i = 0; i < whole.size(); i++) {
            if (whole[i].ok) {
                out[needs[i].want.key] = std::move(whole[i].grid);
            } else if (every) {
                error = whole[i].error;
                every = false;
            }
        }
        return every;
    }
    std::vector<std::vector<GfsGrid::IdxRecord>> parsed(keys.size());
    runLimited(keys.size(), source.maxParallel, [&] (size_t i) {
        // an index does not change once the run has its file: kept for a few minutes (it is a request of its own, 1.6 s from ECMWF), so drawing the next hour or chart starts at once
        const auto url = indexUrl(run, std::get<0>(keys[i]), std::get<1>(keys[i]));
        const auto cacheKey = url + "|" + std::get<2>(keys[i]);
        const auto now = std::chrono::steady_clock::now();
        {
            const std::lock_guard lock{indexMutex};
            const auto found = indexCache.find(cacheKey);
            if (found != indexCache.end() && now - found->second.first < std::chrono::minutes(5)) {
                parsed[i] = found->second.second;
                return;
            }
        }
        {   // an index found missing a moment ago (a run or an hour not posted yet): not asked for again for a couple of minutes
            const std::lock_guard lock{indexMutex};
            const auto absent = indexMissing.find(cacheKey);
            if (absent != indexMissing.end() && now - absent->second < std::chrono::minutes(2)) {
                return;
            }
        }
        const auto idxBytes = config.bytes(url, 0, -1);
        parsed[i] = source.parseIndex ? source.parseIndex(idxBytes.toStdString(), wantsOf[i]) : GfsGrid::parseIdx(idxBytes.toStdString());
        const std::lock_guard lock{indexMutex};
        if (!parsed[i].empty()) {
            if (indexCache.size() > 400) {
                indexCache.clear();
            }
            indexCache[cacheKey] = {now, parsed[i]};
            indexMissing.erase(cacheKey);
        } else {
            if (indexMissing.size() > 2000) {
                indexMissing.clear();
            }
            indexMissing[cacheKey] = now;
        }
    });
    std::map<IndexKey, std::vector<GfsGrid::IdxRecord>> indexes;
    for (size_t i = 0; i < keys.size(); i++) {
        if (parsed[i].empty()) {
            error = notAvailable(source, run, std::get<0>(keys[i]));
            return false;
        }
        indexes[keys[i]] = std::move(parsed[i]);
    }
    std::vector<Result> results(needs.size());
    keptFirst(needs.size(), source.maxParallel, [&] (size_t i) {   // what is kept, on every core; then the downloads and the decoding, a few at a time
        const auto& need = needs[i];
        Result& r = results[i];
        const auto file = fileFor(need.want);
        const auto& index = indexes.at(keyOf(need));
        if (need.hour == 0 && !GfsGrid::find(index, need.want.variable, need.want.level, need.want.forecast, need.want.detail.empty() ? source.defaultDetail : need.want.detail, source.matchRunTime ? run.id() : std::string{})) {
            r.ok = true;   // nothing accumulated yet at hour 0
            r.absent = true;
            return true;
        }
        r.error.clear();
        r.ok = one(run, need.hour, file, index, need.want, r.grid, r.error);
        return r.ok || r.error != notKept;
    });
    bool all = true;
    for (size_t i = 0; i < results.size(); i++) {
        auto& r = results[i];
        if (r.ok) {
            if (!r.absent) {
                out[needs[i].want.key] = std::move(r.grid);
            }
        } else if (all) {
            error = r.error;
            all = false;
        }
    }
    return all;
}

bool GfsData::load(const Run& run, const std::vector<Need>& needs, std::map<std::string, GfsGrid::Grid>& out, std::string& error) const {
    std::map<std::string, GfsGrid::Grid> fields;
    const bool ok = loadFields(run, needs, fields, error);
    WindTurn turn;
    if (source.warp.enabled && windTurnOf(source.id, turn)) {   // (a grid put on latitudes and longitudes still has its winds along the old axes)
        std::set<std::string> turned;
        for (const auto& need : needs) {
            bool east = false;
            const auto other = partnerOf(need.want.variable, east);
            if (other.empty() || !fields.count(need.want.key) || turned.count(need.want.key)) {
                continue;
            }
            const auto matches = [&] (const Need& n) {
                return n.hour == need.hour && n.want.variable == other && n.want.level == need.want.level && n.want.forecast == need.want.forecast && n.want.detail == need.want.detail &&
                       n.want.stat == need.want.stat && fields.count(n.want.key) && !turned.count(n.want.key);
            };
            GfsGrid::Grid alone;
            GfsGrid::Grid * partner = nullptr;
            if (const auto found = std::find_if(needs.begin(), needs.end(), matches); found != needs.end()) {
                partner = &fields[found->want.key];
                turned.insert(found->want.key);
            } else {   // only one component was asked for: the other is read as well, to turn it
                auto want = need.want;
                want.variable = other;
                want.key = "~partner";
                std::map<std::string, GfsGrid::Grid> got;
                std::string why;
                if (!loadFields(run, {{need.hour, want}}, got, why) || !got.count(want.key)) {
                    continue;
                }
                alone = std::move(got[want.key]);
                partner = &alone;
            }
            turned.insert(need.want.key);
            auto& mine = fields[need.want.key];
            turnWinds(east ? mine : *partner, east ? *partner : mine, turn);
        }
    }
    for (auto& [key, grid] : fields) {
        out[key] = std::move(grid);
    }
    return ok;
}
