// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#include "gfs/GfsRender.h"
#include "gfs/RunSchedule.h"
#include "gfs/Servers.h"
#include "gfs/ServerStatus.h"
#include "gfs/NceiInventory.h"
#include "models/PaletteStore.h"
#include <stdexcept>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <thread>
#include <cmath>
#include <cstring>
#include <map>
#include <mutex>
#include <set>
#include <QCoreApplication>
#include <QProcess>
#include <QTimer>
#include <QBuffer>
#include <QImage>
#include <QPainter>
#include <QDateTime>
#include <QRegularExpression>
#include <QDir>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QStandardPaths>
#include <QTimeZone>
#include "common/GlobalVariables.h"
#include "gfs/GfsCache.h"
#include "gfs/GfsChart.h"
#include "gfs/GfsClimate.h"
#include "gfs/GfsData.h"
#include "gfs/GfsModels.h"
#include "gfs/GribScanIndex.h"
#include "mapkit/GlobeMapView.h"
#include "mapkit/WorldRender.h"
#include "hurricane/Coast.h"
#include "models/UtilityGrib.h"
#include "spcrefs/SpcRefsLoader.h"
#include "objects/URL.h"
#include "radar/CitiesExtended.h"
#include "settings/UIPreferences.h"
#include "util/Utility.h"
#include "util/UtilityIO.h"
#include "cfs/CfsArchiveIndex.h"

// the kept frames (the screens' play, tiles, ready bar): a light PNG compression, about 4 times faster to make than Qt's default (35 ms, not 150) and a fifth larger; the same picture.
// A picture saved to a file is written again at full compression (the export adds its footer line).
static constexpr int framePngQuality = 80;

namespace {
    // a model that follows a storm: the hurricane model
    bool isHafs(const std::string& model) {
        const auto * def = GfsModels::find(model);
        return def != nullptr && def->storm;
    }

    GfsData::Source sourceOf(const std::string& model, const std::string& storm = "") {
        const auto * def = GfsModels::find(model);
        return def ? def->source(storm) : GfsData::Source{};   // (every caller has found the model before this)
    }

    GfsData data(const QString& folder, const std::string& model, const std::string& storm = "") {
        GfsData::Config config;
        config.gdalBin = UtilityGrib::gdalBinDir();
        config.cacheFolder = folder;
        config.tail = [] (const std::string& url, long long count) { return URL::getBytesSuffixManaged(url, count); };
        config.bytes = [] (const std::string& url, long long start, long long end) {
            if (url.size() > 4 && url.compare(url.size() - 4, 4, ".bz2") == 0) {   // DWD's files are bzip2: the field is the file unpacked (a first-bytes look gets as much of it)
                const auto packed = URL::getBytesManaged(url);
                if (packed.size() < 20) {
                    return QByteArray{};
                }
                const auto unpacked = UtilityIO::bunzip(packed);
                if (unpacked.isEmpty()) {
                    return QByteArray{};
                }
                return end >= 0 ? unpacked.mid(static_cast<qsizetype>(start), static_cast<qsizetype>(end - start + 1)) : unpacked;
            }
            if (NceiInventory::handles(url)) {   // NCEI's archive: the GRIB1 files' wgrib inventories are put in NOAA's form
                return NceiInventory::index(url);
            }
            if (GribScanIndex::handles(url)) {   // a GRIB2 file with no index: made from the heads of its messages and kept (GribScanIndex)
                return GribScanIndex::index(url);
            }
            if (CfsArchiveIndex::handles(url)) {   // NCEI's monthly CFS analyses have no index: one is made from the file and kept
                return CfsArchiveIndex::index(url);
            }
            if (end < 0 && start == 0 && (url.size() > 4 && url.compare(url.size() - 4, 4, ".idx") == 0)) {   // an index: kept a few minutes in memory (the hours of a chart, and every chart of the run, read the same ones)
                static std::mutex mutex;
                static std::map<std::string, std::pair<QByteArray, qint64>> kept;
                const auto now = QDateTime::currentSecsSinceEpoch();
                {
                    const std::lock_guard lock{mutex};
                    const auto found = kept.find(url);
                    if (found != kept.end() && now - found->second.second < 300) {
                        return found->second.first;
                    }
                }
                auto bytes = URL::getBytesManaged(url);
                if (bytes.size() > 20) {
                    const std::lock_guard lock{mutex};
                    if (kept.size() > 600) {
                        kept.clear();
                    }
                    kept[url] = {bytes, now};
                }
                return bytes;
            }
            return end < 0 && start == 0 ? URL::getBytesManaged(url) : URL::getBytesRangeManaged(url, start, end < 0 ? start + 4 * 1024 * 1024 * 1024LL : end);
        };
        return GfsData{config, sourceOf(model, storm)};
    }

    // when a model has no run: the model it names as its `alternate`, as a sentence for the end of the message; "" when it has none
    std::string alternateHint(const std::string& model) {
        const auto * def = GfsModels::find(model);
        const auto * other = def && !def->alternate.empty() ? GfsModels::find(def->alternate) : nullptr;
        if (other == nullptr) {
            return {};
        }
        const auto name = other->label.substr(0, other->label.find(" ("));   // (without the notes of licence and dates)
        return " Meanwhile choose " + other->id + " (" + name + ") in the model list" + (def->alternateNote.empty() ? std::string{} : ": " + def->alternateNote) + ".";
    }

    // When a model's runs appear is learned from the servers' Last-Modified of the probe file of the runs it still holds (RunSchedule), once for each model in a run of the program, in the
    // background: the lookups and the polling follow it. A model with nothing learned (a server that gives no time) goes by its model file's lag.
    void learnSchedule(const GfsData& gfs) {
        static std::mutex mutex;
        static std::set<std::string> started;
        const auto& source = gfs.model();
        if (source.wrf.enabled || source.custom || source.cycleHours <= 0 || source.cycleHours > 24) {
            return;
        }
        {
            const std::lock_guard lock{mutex};
            if (!started.insert(source.id).second) {
                return;
            }
        }
        std::thread{[gfs] {
            const auto& source = gfs.model();
            const auto mark = gfs.dueCycle(QDateTime::currentDateTimeUtc());
            const int wanted = source.cycleHours >= 6 ? 16 : 36;   // (four days of a 6 hourly model, a day and a half of an hourly one)
            const int gap = source.cycleHours >= 3 ? 2 : 6;      // (a run not up yet, or hours without a run between those that have one: the end of what the server keeps is more missing in a row)
            for (int back = 0, seen = 0, missing = 0; back < wanted * 2 && seen < wanted; back++) {
                const auto t = mark.addSecs(-static_cast<qint64>(back) * source.cycleHours * 3600);
                const GfsData::Run run{t.toString("yyyyMMdd").toStdString(), (t.time().hour() < 10 ? "0" : "") + std::to_string(t.time().hour())};
                if (RunSchedule::known(source.id, run.id())) {
                    seen++;
                    missing = 0;
                    continue;
                }
                const auto url = source.wholeFile ? gfs.fileUrl(run, source.probeHour, source.probeFile) : gfs.indexUrl(run, source.probeHour, source.probeFile);
                if (url.empty() || url.find_first_of("?*") != std::string::npos) {
                    return;
                }
                const auto head = URL::head(url);
                if (head.status == 404 || head.status == 403) {
                    if (++missing > gap) {
                        break;
                    }
                    continue;
                }
                missing = 0;
                if (head.status < 200 || head.status >= 300 || !head.lastModified.isValid()) {
                    return;   // no time from this server
                }
                RunSchedule::record(source.id, run.id(), static_cast<int>(t.secsTo(head.lastModified.toUTC()) / 60));
                seen++;
            }
        }}.detach();
    }

    // the newest published run of a model. A run is expected at its time plus what the model's runs have taken (RunSchedule; the model file's lag until there is a record): when the run found
    // is the newest one that is due, nothing newer can be there before the next one is due, and the answer is kept until two minutes before that (no request at all); a run that is due and not
    // up is asked for every minute until the late end of what is usual, and every three minutes after (a late run is still coming). A model with no schedule (made on this computer) keeps the ten minutes.
    bool newestRun(const GfsData& gfs, GfsData::Run& run, const std::string& storm = "") {
        static std::mutex mutex;
        struct Known {
            GfsData::Run run;
            qint64 until{0};   // seconds since 1970: the answer stands until then
        };
        static std::map<std::string, Known> known;
        std::lock_guard lock{mutex};
        auto& entry = known[gfs.model().id + "/" + storm];   // (a hurricane model has a run for each storm)
        const auto now = QDateTime::currentSecsSinceEpoch();
        if (entry.run.date.empty() || now >= entry.until) {
            GfsData::Run found;
            if (gfs.latestRun(found)) {
                entry.run = found;
                entry.until = now + 600;
                const auto& source = gfs.model();
                if (!source.wrf.enabled && source.cycleHours > 0 && source.cycleHours <= 24 && !(source.custom && source.probeFile == "none")) {
                    learnSchedule(gfs);
                    const auto wait = [&source] (const QDateTime& cycle) {   // minutes after a cycle's time that its run is expected, and the late end
                        auto expected = RunSchedule::expected(source.id, cycle.time().hour());
                        if (expected.typical < 0) {
                            expected = {source.lagHours * 60, source.lagHours * 60 + 60};
                        }
                        return expected;
                    };
                    const auto dueAt = gfs.dueCycle(QDateTime::currentDateTimeUtc());   // the newest cycle whose run is expected by now
                    const auto dueId = dueAt.toString("yyyyMMdd").toStdString() + (dueAt.time().hour() < 10 ? "0" : "") + std::to_string(dueAt.time().hour());
                    if (found.id() == dueId) {   // up to date: look again shortly before the next one is expected
                        auto next = dueAt.addSecs(static_cast<qint64>(source.cycleHours) * 3600);
                        for (int more = 0; more < 24 && !RunSchedule::runsAt(source.id, next.time().hour()); more++) {
                            next = next.addSecs(static_cast<qint64>(source.cycleHours) * 3600);
                        }
                        entry.until = std::max(now + 60, next.toSecsSinceEpoch() + wait(next).typical * 60 - 120);
                    } else if (auto at = QDateTime::fromString(QString::fromStdString(found.id()), "yyyyMMddHH"); at.setTimeZone(QTimeZone::utc()), at.isValid() && dueAt.toSecsSinceEpoch() - at.toSecsSinceEpoch() <= 2 * static_cast<qint64>(source.cycleHours) * 3600 + 3600) {
                        const bool late = now > dueAt.toSecsSinceEpoch() + wait(dueAt).late * 60;
                        entry.until = now + (late ? 180 : 60);   // (at most a cycle behind: the due run is being posted); a model far behind (an archive) keeps the ten minutes
                    }
                }
            }
        }
        run = entry.run;
        return !run.date.empty();
    }
}

GfsRender::Session::Session() {
    // (the cache is tidied by startCacheCleanup, in the background: a screen never waits for it)
    path = GfsCache::folder();   // the same folder for every screen: a field one of them fetched is there for the others, and for the next run of the program
}

GfsRender::Session::~Session() = default;   // nothing to remove: the cache outlives the screen

QString GfsRender::Session::folder() const {
    return path;
}

QString GfsRender::Session::partialGrib(const std::string&, int) const {
    return {};   // the file of what was downloaded for a run and hour is made by GfsData::partialGrib, from the messages in the cache
}

void GfsRender::startCacheCleanup() {
    static std::atomic<bool> running{false};
    auto * timer = new QTimer{QCoreApplication::instance()};
    const auto sweep = [] {
        if (running.exchange(true)) {
            return;   // one at a time
        }
        const int hours = Utility::readPrefInt("MODEL_CACHE_HOURS", GfsCache::defaultHours);
        const auto bytes = static_cast<qint64>(Utility::readPrefInt("MODEL_CACHE_MB", GfsCache::defaultMegabytes)) * 1024 * 1024;
        std::thread{[hours, bytes] {
            GfsCache::prune(hours, bytes);
            running = false;
        }}.detach();
    };
    QObject::connect(timer, &QTimer::timeout, timer, [timer, sweep] {
        sweep();
        timer->start(6 * 3600 * 1000);   // and again every 6 hours while the program is open
    });
    timer->setSingleShot(true);
    timer->start(8000);   // after the program is up and the first screen has drawn
}

qint64 GfsRender::cacheUsage() {
    return GfsCache::usage();
}

void GfsRender::clearCache() {
    GfsCache::clear();
}

GfsRender::SourceCheck GfsRender::checkSource(Session& session, const std::string& model, bool again) {
    SourceCheck result;
    result.model = model;
    const auto started = std::chrono::steady_clock::now();
    int cycleHours = 6, lagHours = 0;
    std::string server, movedTo;
    bool expectRecent = true, remember = false;   // remember: the result says something about the server (not that GDAL is missing here)
    const auto finish = [&] {
        result.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
        if (remember) {
            ServerStatus::setPlaces(model, server, movedTo);   // (before the record: the record's state reads them)
            ServerStatus::record(model, result.ok, result.skipped, result.run, result.detail, cycleHours, lagHours, expectRecent, QDateTime::currentDateTimeUtc(), again);
        }
        return result;
    };
    const auto * def = GfsModels::find(model);
    if (def == nullptr) {
        result.detail = "not a model of this build";
        return finish();
    }
    result.label = def->label;
    if (def->storm) {
        result.skipped = true;
        result.detail = "needs an active storm to look at";
        return finish();
    }
    if (def->noCheck) {   // (source_check = off in its file)
        result.skipped = true;
        result.detail = "not checked" + (def->noCheckWhy.empty() ? std::string{} : ": " + def->noCheckWhy);
        return finish();
    }
    if (UtilityGrib::gdalBinDir().empty()) {
        result.detail = "GDAL not found";
        return finish();
    }
    const auto gfs = data(session.folder(), model);
    cycleHours = std::max(1, gfs.model().cycleHours);
    lagHours = std::max(0, gfs.model().lagHours);
    expectRecent = gfs.model().checkRun.size() != 10;
    remember = true;
    if (gfs.model().netcdf) {   // its fields are read through GDAL's NetCDF driver, which a trimmed GDAL (the Windows package's) may not have
        static const bool hasDriver = [] {
            QProcess formats;
            formats.start(QString::fromStdString(UtilityGrib::gdalBinDir()) + "/gdalinfo", {"--formats"});
            formats.waitForFinished(15000);
            return QString::fromUtf8(formats.readAllStandardOutput()).contains("netCDF", Qt::CaseInsensitive);
        }();
        if (!hasDriver) {
            remember = false;
            result.detail = "the GDAL in use has no NetCDF driver, so this model's fields cannot be read";
            return finish();
        }
    }
    GfsData::Run run;
    if (gfs.model().checkRun.size() == 10) {   // an archive: it has no recent run, so a day it covers is looked at
        run = GfsData::Run{gfs.model().checkRun.substr(0, 8), gfs.model().checkRun.substr(8, 2)};
    } else if (!gfs.latestRun(run)) {
        result.detail = "no run found on the server (offline, or the files moved)." + alternateHint(model);
        return finish();
    }
    result.run = run.id();
    gfs.placesOf(run, server, movedTo);
    const GfsChart::Product * product = nullptr;
    for (const auto& p : GfsChart::products()) {
        if (p.source == model) {
            product = &p;
            break;
        }
    }
    if (product == nullptr) {
        result.detail = "run " + run.id() + " found; the model has no charts";
        return finish();
    }
    int hour = def->hours.empty() ? 0 : def->hours.front().from;
    if (hour == 0 && !GfsChart::needs(*product, 6).empty() && def->hours.size() && def->hours.front().to >= 6) {
        hour = def->hours.front().step > 6 ? def->hours.front().step : 6;   // hour 0 has no accumulations: a chart is checked at a later hour
    }
    std::string detail;
    auto needs = GfsChart::needs(*product, hour);
    if (needs.empty() && product->pool.active()) {   // a pooled chart (ENS-ALL) has no needs of its own: its members are read by pooledGrids, so the model's own file is asked for the field of the first member
        const auto& member = GfsChart::poolMembers().front();
        needs.push_back({hour, GfsData::Want{member.tag, product->pool.variable, product->pool.level, "", "", member.stat, ""}});
    }
    result.ok = gfs.check(run, needs, detail);
    result.detail = "run " + run.id() + ", " + product->id + " f" + std::to_string(hour) + ": " + detail;
    if (!result.ok && gfs.model().checkRun.size() != 10 && (detail.find("no index for") != std::string::npos || detail.find("is not there") != std::string::npos)) {
        // a run that is still being posted has its first hours and not yet its later ones (the RRFS puts out an hour about every two minutes): a young run that lacks the hour is not a
        // failure while the run before it has it. An old run that lacks it is one.
        auto started = QDateTime::fromString(QString::fromStdString(run.id()), "yyyyMMddHH");
        started.setTimeZone(QTimeZone::utc());
        const int step = std::max(1, gfs.model().cycleHours);
        if (started.isValid() && started.secsTo(QDateTime::currentDateTimeUtc()) < static_cast<qint64>(step + gfs.model().lagHours + 2) * 3600) {
            const auto before = started.addSecs(-static_cast<qint64>(step) * 3600);
            const GfsData::Run earlier{before.toString("yyyyMMdd").toStdString(), before.toString("HH").toStdString()};
            std::string again;
            if (gfs.check(earlier, needs, again)) {
                result.ok = true;
                result.run = earlier.id();
                result.detail = "run " + run.id() + " is still being posted (" + detail + "); run " + earlier.id() + ", " + product->id + " f" + std::to_string(hour) + ": " + again;
            }
        }
    }
    return finish();
}

CatalogCheck::Report GfsRender::checkCatalog(Session& session, const std::string& model) {
    CatalogCheck::Report skipped;
    skipped.model = model;
    const auto * def = GfsModels::find(model);
    if (def == nullptr) {
        skipped.note = "not a model of this build";
        return skipped;
    }
    skipped.label = def->label;
    if (def->storm) {
        skipped.note = "needs an active storm to look at";
        return skipped;
    }
    if (def->noCheck) {
        skipped.note = def->noCheckWhy.empty() ? std::string{"left out of the check (source_check = off)"} : def->noCheckWhy;
        return skipped;
    }
    if (UtilityGrib::gdalBinDir().empty()) {
        skipped.note = "GDAL not found";
        return skipped;
    }
    const auto gfs = data(session.folder(), model);
    GfsData::Run run;
    if (gfs.model().checkRun.size() == 10) {
        run = GfsData::Run{gfs.model().checkRun.substr(0, 8), gfs.model().checkRun.substr(8, 2)};
    } else if (!gfs.latestRun(run)) {
        skipped.note = "no run found on the server (offline, or the files moved)";
        return skipped;
    }
    // what every chart of the model asks for at the first hour and, for the accumulations, at the next one
    std::vector<GfsData::Need> needs;
    int later = def->hours.empty() ? 0 : (def->hours.front().step > 6 ? def->hours.front().step : 6);
    if (!def->hours.empty() && def->hours.front().to < later) {
        later = def->hours.front().to;
    }
    const int first = def->hours.empty() ? 0 : def->hours.front().from;
    int charts = 0;
    for (const auto& product : GfsChart::products()) {
        if (product.source != model) {
            continue;
        }
        charts++;
        for (const int hour : {first, later}) {
            for (auto& need : GfsChart::needs(product, hour)) {
                needs.push_back(std::move(need));
            }
        }
    }
    if (charts == 0) {
        skipped.note = "the model has no charts";
        skipped.run = run.id();
        return skipped;
    }
    bool had = false;
    const auto before = CatalogCheck::keptFound(model, had);
    auto inventory = gfs.inventory(run, needs);
    // a field may be in only some hours' files (a 12 hour maximum is where a period ends), and which hours those are moves with the run: what the first two hours
    // did not list is looked for at the hours of the next two days that are valid at 00, 06, 12 or 18Z, before it is called missing
    std::set<std::string> missing;
    for (const auto& field : inventory.gone) {
        missing.insert(CatalogCheck::key(field));
    }
    if (!missing.empty()) {
        const int cycle = std::atoi(run.cycle.c_str());
        std::vector<int> others;
        for (int hour = 1; hour <= 48; hour++) {
            const bool offered = std::any_of(def->hours.begin(), def->hours.end(), [hour] (const auto& h) { return hour >= h.from && hour <= h.to && (hour - h.from) % std::max(h.step, 1) == 0; });
            if ((cycle + hour) % 6 == 0 && offered && hour != first && hour != later) {
                others.push_back(hour);
            }
        }
        // the charts say what they ask for at each of those hours (a window's text moves with the hour)
        std::vector<GfsData::Need> again;
        std::set<std::string> taken;
        for (const auto& product : GfsChart::products()) {
            if (product.source != model) {
                continue;
            }
            for (const int hour : others) {
                for (auto& need : GfsChart::needs(product, hour)) {
                    const auto key = CatalogCheck::key({need.want.variable, need.want.level, need.want.detail, gfs.fileOfWant(need.want)});
                    if (missing.count(key) != 0 && taken.insert(key + "|" + std::to_string(need.hour) + "|" + need.want.forecast).second) {
                        again.push_back(std::move(need));
                    }
                }
            }
        }
        if (!again.empty()) {
            std::set<std::string> there;
            for (const auto& field : gfs.inventory(run, again).found) {
                there.insert(CatalogCheck::key(field));
            }
            std::vector<CatalogCheck::Field> still;
            for (auto& field : inventory.gone) {
                (there.count(CatalogCheck::key(field)) ? inventory.found : still).push_back(field);
            }
            inventory.gone = std::move(still);
        }
    }
    auto report = CatalogCheck::make(model, run.id(), inventory, before, had);
    report.label = def->label;
    for (const auto& product : GfsChart::products()) {   // which charts ask for each field (by the same key as the inventory's fields)
        if (product.source != model) {
            continue;
        }
        std::set<std::string> mine;
        for (const int hour : {first, later}) {
            for (const auto& need : GfsChart::needs(product, hour)) {
                mine.insert(CatalogCheck::key({need.want.variable, need.want.level, need.want.detail, gfs.fileOfWant(need.want)}));
            }
        }
        for (const auto& key : mine) {
            report.usedBy[key].push_back(product.id);
        }
    }
    CatalogCheck::keep(report);
    return report;
}

bool GfsRender::firstHourMissing(Session& session, const std::string& model, const std::string& param, const std::string& runId) {
    const auto * def = GfsModels::find(model);
    const auto * product = GfsChart::product(param, model);
    if (def == nullptr || product == nullptr || def->hours.empty() || def->hours.front().from != 0 || runId.size() != 10) {
        return false;
    }
    const auto gfs = data(session.folder(), model);
    const GfsData::Run run{runId.substr(0, 8), runId.substr(8, 2)};
    const auto atFirst = GfsChart::needs(*product, 0);
    if (atFirst.empty()) {
        return false;
    }
    std::string detail;
    const int next = def->hours.front().step > 0 ? def->hours.front().step : 1;
    const auto atNext = GfsChart::needs(*product, next);
    // a chart made only of accumulations has nothing at hour 0 (and is then there at the next hour)
    const bool onlyAccumulations = std::all_of(atFirst.begin(), atFirst.end(), [] (const GfsData::Need& need) { return !need.want.forecast.empty(); });
    if (gfs.check(run, atFirst, detail) && !onlyAccumulations) {
        return false;
    }
    if (atNext.empty() || !gfs.check(run, atNext, detail)) {
        return false;   // the next hour is not there either: the run is not there, or the connection is lost; that says nothing about hour 0
    }
    return true;
}

namespace {
    // the fields of a chart at a subhourly time: every record asked for is the one of that minute of the lead ("195 min fcst"; the accumulations from the start "0-195 min acc fcst"); the windows
    // of an hour or more (the hour's maximum, a 3 hour amount) are not in those files and are left as they are
    std::vector<GfsData::Need> subhourlyNeeds(std::vector<GfsData::Need> needs, int minutes) {
        const std::string at = std::to_string(minutes);
        for (auto& need : needs) {
            auto& f = need.want.forecast;
            const bool hourly = f.size() > 10 && f.compare(f.size() - 10, 10, " hour fcst") == 0 && f.find('-') == std::string::npos;
            if (f.empty() || hourly) {
                f = at + " min fcst";
            } else if (f.compare(0, 2, "0-") == 0 && f.size() > 14 && f.compare(f.size() - 14, 14, " hour acc fcst") == 0) {
                f = "0-" + at + " min acc fcst";
            }
        }
        return needs;
    }

    // a 15 minute analysis (RTMA-RU): every record is asked of the analysis of that moment (hour 0 of the run, so many minutes after it)
    std::vector<GfsData::Need> analysisNeeds(std::vector<GfsData::Need> needs, int minutes) {
        for (auto& need : needs) {
            need.hour = 0;
            need.want.lead = minutes;
        }
        return needs;
    }
}

std::vector<int> GfsRender::availableHours(Session& session, const std::string& model, const std::string& param, const std::string& runId, const std::vector<int>& hours, const std::string& storm) {
    const auto * def = GfsModels::find(model);
    const auto * product = GfsChart::product(param, model);
    if (def == nullptr || product == nullptr || def->source(storm).custom || def->source(storm).tarMember || runId.size() != 10 || hours.empty()) {
        return {};
    }
    const auto gfs = data(session.folder(), model, storm);
    const GfsData::Run run{runId.substr(0, 8), runId.substr(8, 2)};
    std::vector<char> there(hours.size(), 0);
    std::atomic<size_t> next{0};
    const auto work = [&] {
        for (size_t i = next++; i < hours.size(); i = next++) {
            const auto needs = GfsChart::needs(*product, hours[i]);
            // a chart made only of accumulations has nothing at hour 0
            if (needs.empty() || (hours[i] == 0 && std::all_of(needs.begin(), needs.end(), [] (const GfsData::Need& n) { return !n.want.forecast.empty(); }))) {
                continue;
            }
            std::string detail;
            bool ok = gfs.check(run, needs, detail);
            if (!ok) {   // what the drawing does when the chart's own fields are not all there: the chart's pieces (the echoes without the helicity outlines, the 1 hour amounts)
                if (const auto pieces = GfsChart::fallbackNeeds(*product, hours[i]); !pieces.empty()) {
                    ok = gfs.check(run, pieces, detail);
                }
            }
            there[i] = ok ? 1 : 0;
        }
    };
    std::vector<std::thread> threads;
    for (int t = 0; t < 6; t++) {
        threads.emplace_back(work);
    }
    for (auto& t : threads) {
        t.join();
    }
    std::vector<int> out;
    for (size_t i = 0; i < hours.size(); i++) {
        if (there[i]) {
            out.push_back(hours[i]);
        }
    }
    return out;   // (empty: nothing could be told, a lost connection or a run not there: the screen keeps the model's hours)
}

bool GfsRender::newestAnalysis(Session& session, const std::string& model, const std::string& param, int back, std::string& run, int& minutes) {
    auto at = QDateTime::currentDateTimeUtc();
    at = QDateTime{at.date(), QTime{at.time().hour(), at.time().minute() / 15 * 15}, QTimeZone::utc()};
    for (int quarter = 0; quarter < 24; quarter++) {
        const auto newest = at.addSecs(-900LL * quarter);
        auto from = newest.addSecs(-3600LL * back);
        from = QDateTime{from.date(), QTime{from.time().hour(), 0}, QTimeZone::utc()};
        const auto id = from.toString("yyyyMMddHH").toStdString();
        const int lead = static_cast<int>(from.secsTo(newest) / 60);
        if (!availableMinutes(session, model, param, id, {lead}).empty()) {
            run = id;
            minutes = lead;
            return true;
        }
    }
    return false;
}

bool GfsRender::analysisReports(Session& session, const std::string& model, const std::string& runId, int minutes, long validSeconds, std::vector<SurfaceStation>& stations, std::string& error) {
    const auto * temperature = GfsChart::product("2m_temp_10m_wnd", model);
    const auto * dewpoint = GfsChart::product("2m_dewp_10m_wnd", model);
    const auto * timing = GfsModels::find(model);
    if (temperature == nullptr || dewpoint == nullptr || runId.size() != 10) {
        error = model + " has no temperature and dew point analysis";
        return false;
    }
    auto gfs = data(session.folder(), model);
    const GfsData::Run run{runId.substr(0, 8), runId.substr(8, 2)};
    const bool quarter = timing != nullptr && timing->quarterAnalysis;
    const int hour = quarter ? 0 : (minutes + 59) / 60;
    const auto needsAt = [&] (std::vector<GfsData::Need> needs) {
        return quarter ? analysisNeeds(std::move(needs), minutes) : minutes > 0 ? subhourlyNeeds(std::move(needs), minutes) : needs;
    };
    static const GfsClimate climate{UtilityGrib::gdalBinDir()};
    GfsChart::Grids warm, damp;
    if (!gfs.load(run, needsAt(GfsChart::needs(*temperature, hour)), warm, error) || !gfs.load(run, needsAt(GfsChart::needs(*dewpoint, hour)), damp, error)) {
        return false;
    }
    if (temperature->derive) {
        temperature->derive(warm, GfsChart::Context{hour, run, &climate, temperature->source});   // (the wind's components)
    }
    const auto t = temperature->fill(warm), d = dewpoint->fill(damp);   // (degrees C)
    const auto u = warm.find("u"), v = warm.find("v");
    if (t.empty() || d.empty()) {
        error = "the analysis has no temperature or dew point";
        return false;
    }
    std::vector<SurfaceStation> kept;
    for (auto station : stations) {
        const double lon = station.lon, lat = station.lat;
        const float tc = t.sample(lon, lat), dc = d.sample(lon, lat);
        if (std::isnan(tc) || std::isnan(dc)) {
            continue;
        }
        station.seconds = validSeconds;
        station.temperature = tc;
        station.dewPoint = std::min<double>(dc, tc);
        station.windGust = SurfaceStation::missing;
        station.windSpeed = SurfaceStation::missing;
        station.windDirection = SurfaceStation::missing;
        if (u != warm.end() && v != warm.end()) {
            const float wu = u->second.sample(lon, lat), wv = v->second.sample(lon, lat);
            if (!std::isnan(wu) && !std::isnan(wv)) {
                station.windSpeed = std::hypot(wu, wv) * 1.943844;
                station.windDirection = std::fmod(std::atan2(-wu, -wv) * 180.0 / M_PI + 360.0, 360.0);
            }
        }
        kept.push_back(std::move(station));
    }
    stations = std::move(kept);
    return true;
}

std::vector<int> GfsRender::availableMinutes(Session& session, const std::string& model, const std::string& param, const std::string& runId, const std::vector<int>& minutes) {
    const auto * def = GfsModels::find(model);
    const auto * product = GfsChart::product(param, model);
    if (def == nullptr || product == nullptr || runId.size() != 10 || minutes.empty()) {
        return {};
    }
    const auto gfs = data(session.folder(), model, "");
    const GfsData::Run run{runId.substr(0, 8), runId.substr(8, 2)};
    std::vector<char> there(minutes.size(), 0);
    std::atomic<size_t> next{0};
    const auto work = [&] {
        for (size_t i = next++; i < minutes.size(); i = next++) {
            const bool analysis = def->quarterAnalysis;
            const int hour = analysis ? 0 : (minutes[i] + 59) / 60;
            const auto timed = [analysis] (std::vector<GfsData::Need> needs, int at) { return analysis ? analysisNeeds(std::move(needs), at) : subhourlyNeeds(std::move(needs), at); };
            std::string detail;
            bool ok = gfs.check(run, timed(GfsChart::needs(*product, hour), minutes[i]), detail);
            if (!ok) {
                if (const auto pieces = GfsChart::fallbackNeeds(*product, hour); !pieces.empty()) {
                    ok = gfs.check(run, timed(pieces, minutes[i]), detail);
                }
            }
            there[i] = ok ? 1 : 0;
        }
    };
    std::vector<std::thread> threads;
    for (int t = 0; t < 6; t++) {
        threads.emplace_back(work);
    }
    for (auto& t : threads) {
        t.join();
    }
    std::vector<int> out;
    for (size_t i = 0; i < minutes.size(); i++) {
        if (there[i]) {
            out.push_back(minutes[i]);
        }
    }
    return out;
}

bool GfsRender::hasFields(Session& session, const std::string& model, const std::string& param, const std::string& runId, int hour) {
    const auto * def = GfsModels::find(model);
    const auto * product = GfsChart::product(param, model);
    if (def == nullptr || product == nullptr || def->source("").custom || def->source("").tarMember || runId.size() != 10) {
        return false;
    }
    auto needs = GfsChart::needs(*product, hour);
    if (needs.empty()) {
        return false;
    }
    for (auto& need : needs) {
        need.want.forecast.clear();   // (any kind of record of the variable and level)
        need.want.detail.clear();
    }
    const auto gfs = data(session.folder(), model, "");
    std::string detail;
    return gfs.check(GfsData::Run{runId.substr(0, 8), runId.substr(8, 2)}, needs, detail);
}

bool GfsRender::drawsModel(const std::string& model) {
    return GfsModels::draws(model);
}

bool GfsRender::handles(const std::string& model, const std::string& param) {
    return GfsModels::draws(model) && GfsChart::product(param, model) != nullptr;
}

std::map<int, double> GfsRender::pointSeries(Session& session, const std::string& model, const std::string& runId, const std::vector<int>& hours, const GfsData::Want& want, double lat, double lon, std::string& error) {
    std::map<int, double> out;
    if (runId.size() < 10) {
        error = "no run";
        return out;
    }
    auto gfs = data(session.folder(), model);
    const GfsData::Run run{runId.substr(0, 8), runId.substr(8, 2)};
    GfsData::Box box;
    box.west = std::max(-180.0, std::floor(lon) - 1.0);
    box.east = std::min(180.0, std::floor(lon) + 2.0);
    box.south = std::max(-90.0, std::floor(lat) - 1.0);
    box.north = std::min(90.0, std::floor(lat) + 2.0);
    gfs.setBox(box);
    for (const int hour : hours) {
        auto w = want;
        w.key = "h" + std::to_string(hour);
        std::map<std::string, GfsGrid::Grid> got;
        std::string message;
        out[hour] = gfs.load(run, {{hour, w}}, got, message) && got.count(w.key) ? static_cast<double>(got.at(w.key).sample(lon, lat)) : std::nan("");
        if (!message.empty()) {
            error = message;
        }
    }
    return out;
}

bool GfsRender::columns(Session& session, const std::string& model, const std::string& runId, int hour, const std::vector<std::pair<double, double>>& places, std::vector<SoundingProfile>& out, std::string& error) {
    auto gfs = data(session.folder(), model);
    if (runId.size() < 10 || places.empty()) {
        error = "no run";
        return false;
    }
    GfsData::Run run{runId.substr(0, 8), runId.substr(8, 2)};
    double south = places.front().first, north = south, west = places.front().second, east = west;
    for (const auto& [lat, lon] : places) {
        south = std::min(south, lat);
        north = std::max(north, lat);
        west = std::min(west, lon);
        east = std::max(east, lon);
    }
    GfsData::Box box;
    box.west = std::max(-180.0, std::floor(west) - 2.0);
    box.east = std::min(180.0, std::floor(east) + 3.0);
    box.south = std::max(-90.0, std::floor(south) - 2.0);
    box.north = std::min(90.0, std::floor(north) + 3.0);
    gfs.setBox(box);
    static const int levels[] = {1000, 975, 950, 925, 900, 850, 800, 750, 700, 650, 600, 550, 500, 450, 400, 350, 300, 250, 200, 150, 100};
    std::vector<GfsData::Need> needs;
    const auto want = [&] (const std::string& key, const std::string& variable, const std::string& level) {
        GfsData::Want w;
        w.key = key;
        w.variable = variable;
        w.level = level;
        needs.push_back({hour, w});
    };
    for (const int p : levels) {
        const auto level = std::to_string(p) + " mb", tag = std::to_string(p);
        want("H" + tag, "HGT", level);
        want("T" + tag, "TMP", level);
        want("R" + tag, "RH", level);
        want("U" + tag, "UGRD", level);
        want("V" + tag, "VGRD", level);
    }
    want("PS", "PRES", "surface");
    want("HS", "HGT", "surface");
    want("T2", "TMP", "2 m above ground");
    want("D2", "DPT", "2 m above ground");
    want("R2", "RH", "2 m above ground");
    want("U10", "UGRD", "10 m above ground");
    want("V10", "VGRD", "10 m above ground");
    std::map<std::string, GfsGrid::Grid> got;
    std::string message;
    for (int attempt = 0; attempt < 3; attempt++) {   // a busy server drops some: ask again for what is missing
        std::vector<GfsData::Need> still;
        for (const auto& need : needs) {
            if (got.count(need.want.key) == 0) {
                still.push_back(need);
            }
        }
        if (still.empty()) {
            break;
        }
        std::map<std::string, GfsGrid::Grid> more;
        gfs.load(run, still, more, message);
        got.insert(more.begin(), more.end());
        if (more.empty() && attempt > 0) {
            break;
        }
    }
    // a model that gives specific humidity and no relative humidity (the NSSL MPAS, the AIFS): it is asked for where the temperature came without
    needs.clear();
    for (const int p : levels) {
        const auto tag = std::to_string(p);
        if (got.count("T" + tag) > 0 && got.count("R" + tag) == 0) {
            want("Q" + tag, "SPFH", tag + " mb");
        }
    }
    if (got.count("T2") > 0 && got.count("D2") == 0 && got.count("R2") == 0) {
        want("Q2", "SPFH", "2 m above ground");
    }
    if (!needs.empty()) {
        std::map<std::string, GfsGrid::Grid> more;
        std::string ignored;
        gfs.load(run, needs, more, ignored);
        got.insert(more.begin(), more.end());
    }
    out.clear();
    for (const auto& [lat, lon] : places) {
    const auto at = [&] (const std::string& key) {
        const auto found = got.find(key);
        return found == got.end() ? static_cast<double>(std::nanf("")) : static_cast<double>(found->second.sample(lon, lat));
    };
    const auto fromSpecific = [] (double tc, double q, double hPa) {   // the dew point of air with q kg of vapor in each kg, at hPa; never over the temperature
        if (std::isnan(q) || q <= 0.0) {
            return std::nan("");
        }
        const double g = std::log(q * hPa / (0.622 + 0.378 * q) / 6.1094);   // (the log of the vapor pressure over that at 0 C)
        return std::min(tc, 243.04 * g / (17.625 - g));
    };
    const auto dewpoint = [] (double tc, double rh) {   // Magnus
        if (std::isnan(rh) || rh <= 0.0) {
            return std::nan("");
        }
        const double g = std::log(rh / 100.0) + 17.625 * tc / (243.04 + tc);
        return 243.04 * g / (17.625 - g);
    };
    SoundingProfile p;
    // (GDAL hands temperatures over in Celsius already; a source that gave Kelvin is told by its size)
    const auto celsius = [] (double v) { return v > 150.0 ? v - 273.15 : v; };
    const double psfc = at("PS") / 100.0;
    const auto addLevel = [&p] (double pres, double hght, double tc, double td, double u, double v) {
        p.pres.push_back(pres);
        p.hght.push_back(std::isnan(hght) ? -9999.0 : hght);
        p.tmpc.push_back(std::isnan(tc) ? -9999.0 : tc);
        p.dwpc.push_back(std::isnan(td) ? -9999.0 : td);
        if (std::isnan(u) || std::isnan(v)) {
            p.wdir.push_back(-9999.0);
            p.wspd.push_back(-9999.0);
        } else {
            double dir = std::fmod(270.0 - std::atan2(v, u) * 180.0 / 3.14159265358979, 360.0);
            dir = dir < 0 ? dir + 360.0 : dir;
            p.wdir.push_back(dir);
            p.wspd.push_back(std::hypot(u, v) * 1.943844);
        }
    };
    if (!std::isnan(psfc)) {
        const double t2 = celsius(at("T2"));
        double td2 = celsius(at("D2"));
        if (std::isnan(td2)) {
            td2 = dewpoint(t2, at("R2"));
        }
        if (std::isnan(td2)) {
            td2 = fromSpecific(t2, at("Q2"), psfc);
        }
        addLevel(psfc, at("HS"), t2, td2, at("U10"), at("V10"));
    }
    for (const int level : levels) {
        if (!std::isnan(psfc) && level >= psfc - 1.0) {   // below the ground: the model fills these in, they are not the air
            continue;
        }
        const auto tag = std::to_string(level);
        const double tc = celsius(at("T" + tag));
        if (std::isnan(tc)) {
            continue;
        }
        double td = dewpoint(tc, at("R" + tag));
        if (std::isnan(td)) {
            td = fromSpecific(tc, at("Q" + tag), level);
        }
        addLevel(level, at("H" + tag), tc, td, at("U" + tag), at("V" + tag));
    }
    p.latitude = lat;
    out.push_back(std::move(p));
    }
    if (std::all_of(out.begin(), out.end(), [] (const SoundingProfile& c) { return c.size() < 5; })) {
        error = "only " + std::to_string(out.front().size()) + " levels of " + model + " could be read" + (message.empty() ? std::string{} : ": " + message);
        return false;
    }
    return true;
}

bool GfsRender::columnProfile(Session& session, const std::string& model, const std::string& runId, int hour, double lat, double lon, SoundingProfile& out, std::string& error) {
    std::vector<SoundingProfile> one;
    if (!columns(session, model, runId, hour, {{lat, lon}}, one, error)) {
        return false;
    }
    auto p = std::move(one.front());
    p.station = model + " " + runId + " F" + std::to_string(hour);
    const auto valid = QDateTime::fromString(QString::fromStdString(runId), "yyyyMMddHH").addSecs(hour * 3600LL);
    p.validTime = valid.toString("yyMMdd/HHmm").toStdString();
    p.finalize();
    out = std::move(p);
    return true;
}

bool GfsRender::winterIce(long valid, WinterIce::Field& out, std::string& error) {
    Session session;
    const auto gfs = data(session.folder(), "NBM");
    GfsData::Run newest;
    if (!newestRun(gfs, newest)) {
        error = "could not find a run of the National Blend of Models";
        return false;
    }
    auto start = QDateTime::fromString(QString::fromStdString(newest.id()), "yyyyMMddHH");
    start.setTimeZone(QTimeZone::utc());
    const auto first = std::min(start, QDateTime::fromSecsSinceEpoch(valid - 3600, QTimeZone::utc()));
    for (int back = 0; back < 3; back++) {
        const auto at = first.addSecs(-3600LL * back);
        const auto hour = static_cast<int>((valid - at.toSecsSinceEpoch()) / 3600);
        if (hour > 36) {
            break;
        }
        const GfsData::Run run{at.toString("yyyyMMdd").toStdString(), at.toString("HH").toStdString()};
        const auto lead = std::to_string(hour);
        const auto want = [] (const char * key, const char * variable, const std::string& forecast, const char * detail) {
            GfsData::Want w;
            w.key = key;
            w.variable = variable;
            w.level = "surface";
            w.forecast = forecast;
            w.detail = detail;
            return w;
        };
        GfsChart::Grids grids;
        error.clear();
        if (gfs.load(run, hour, {want("zr", "PTYPE", lead + " hour fcst", "prob >=3 <4"), want("ip", "PTYPE", lead + " hour fcst", "prob >=8 <9"),
                                 want("pop", "APCP", std::to_string(hour - 1) + "-" + lead + " hour acc fcst", "prob >0.254")}, grids, error) &&
            WinterIce::make(grids["zr"], grids["ip"], grids["pop"], out)) {
            out.valid = valid;
            out.run = run.id();
            return true;
        }
    }
    if (error.empty()) {
        error = "the National Blend of Models has no chances of ice for that hour";
    }
    return false;
}

bool GfsRender::latestCycle(const std::string& model, std::string& cycle, const std::string& storm, std::string * date) {
    const auto gfs = data({}, model, storm);
    GfsData::Run run;
    if (!newestRun(gfs, run, storm)) {
        return false;
    }
    cycle = run.cycle + "Z";
    if (date != nullptr) {
        *date = run.date;
    }
    return true;
}

namespace {
    // The first set of lines of the chart from each of `others`, for the same valid time as `run` + `hour`, drawn on `chart` over the screen's own lines: one color for each model and no fill. The
    // others' runs are their newest one at or before this run's time that they make (a model that runs every 12 hours uses its 12Z run for an 18Z one), the hour moved to keep the valid time.
    // Another model's chart for a valid time: the model's newest run at or before the base chart's run `start` (up to three cycles back) that offers the hour the valid time falls on, its fields read
    // for the chart's needs. False with the reason in `error` when the model has no run, no hour or no data for it. (The matching of section 10 of the plan: the other models' lines and a cross fill.)
    bool loadMatching(GfsRender::Session& session, const std::string& other, const GfsChart::Product& product, const QDateTime& start, const QDateTime& valid, GfsChart::Grids& loaded, GfsData::Run& used, int& usedHour, std::string& error) {
        auto gfs = data(session.folder(), other);
        GfsData::Run newest;
        if (!newestRun(gfs, newest)) {
            error = "could not find a " + other + " run";
            return false;
        }
        auto newestTime = QDateTime::fromString(QString::fromStdString(newest.id()), "yyyyMMddHH");
        newestTime.setTimeZone(QTimeZone::utc());
        auto t = std::min(start, newestTime);
        const int step = gfs.model().cycleHours;
        while (t.time().hour() % step != 0) {
            t = t.addSecs(-3600);
        }
        const auto * def = GfsModels::find(other);
        std::string why;
        bool ok = false;
        for (int back = 0; back < 3 && !ok; back++, t = t.addSecs(-static_cast<qint64>(step) * 3600)) {
            int h = static_cast<int>((valid.toSecsSinceEpoch() - t.toSecsSinceEpoch()) / 3600);
            int usedHourOverride = -1;
            bool offered = def == nullptr;
            for (const auto& range : def ? def->hours : std::vector<GfsModels::Hours>{}) {
                offered = offered || (h >= range.from && h <= range.to && (h - range.from) % range.step == 0);
            }
            // (a field for a period, the SPC's daily GEFS chances, holds for every hour of the period that ends at its hour: a frame inside the period takes the field that ends after it)
            if (!offered && other == "SPCGEFS" && def != nullptr) {
                for (const auto& range : def->hours) {
                    for (int end = range.from; end <= range.to && !offered; end += range.step) {
                        if (h <= end && h > end - 24) {
                            offered = true;
                            usedHourOverride = end;
                        }
                    }
                }
            }
            if (!offered) {
                why = other + " has no forecast for " + valid.toString("ddd HH").toStdString() + "Z from its " + t.toString("HH").toStdString() + "Z run (hour " + std::to_string(h) + ")";
                continue;
            }
            if (usedHourOverride >= 0) {
                h = usedHourOverride;
            }
            used = {t.toString("yyyyMMdd").toStdString(), t.toString("HH").toStdString()};
            usedHour = h;
            loaded.clear();
            ok = gfs.load(used, GfsChart::needs(product, h), loaded, why);
        }
        if (!ok) {
            error = why.empty() ? other + " could not be read" : why;
        }
        return ok;
    }

    // Another model's chart laid over this one's as a translucent fill: its fields for the valid time of `run` + `hour` (loadMatching), its own fill made from them and its own scale, put in the chart's
    // grids under a key the picture's legend and read-out already know ("...fill|name"). A grid of another spacing needs nothing: the picture samples every grid by the pixel's place. When the
    // other model has no field for that time the chart is left as it is and its title says so (the base chart is what was asked for).
    void addCrossFill(GfsRender::Session& session, GfsChart::Product& chart, GfsChart::Grids& grids, const GfsData::Run& run, int hour, const std::string& model, const std::string& other, const std::string& otherChartIn) {
        const std::string linesMark = "@lines";   // "thunder_4hr@lines": the chart's field as lines (every 10 per cent of a chance) instead of a translucent fill
        const bool asLines = otherChartIn.size() > linesMark.size() && otherChartIn.compare(otherChartIn.size() - linesMark.size(), linesMark.size(), linesMark) == 0;
        const std::string otherChart = asLines ? otherChartIn.substr(0, otherChartIn.size() - linesMark.size()) : otherChartIn;
        auto start = QDateTime::fromString(QString::fromStdString(run.id()), "yyyyMMddHH");
        start.setTimeZone(QTimeZone::utc());
        const auto valid = start.addSecs(static_cast<qint64>(hour) * 3600);
        const auto * product = GfsChart::product(otherChart, other);
        std::string problem;
        GfsChart::Grids loaded;
        GfsData::Run used;
        int usedHour = 0;
        if (other == model && otherChart == chart.id) {
            problem = "it is the chart itself";
        } else if (product == nullptr || !product->fill) {
            problem = other + " has no fill chart " + otherChart;
        } else if (!loadMatching(session, other, *product, start, valid, loaded, used, usedHour, problem)) {
            // (the reason is in `problem`)
        } else {
            static const GfsClimate climate{UtilityGrib::gdalBinDir()};
            if (product->derive) {
                product->derive(loaded, GfsChart::Context{usedHour, used, &climate, product->source});
            }
            auto fill = product->fill(loaded);
            if (fill.empty()) {
                problem = "its field is empty";
            } else {
                const auto name = other + " " + used.cycle + "Z: " + (product->fillTitleFor ? product->fillTitleFor(usedHour) : product->fillTitle);
                if (asLines) {   // lines of the field, over the chart's own fill (which stays as it is): every `legendStep` (10 per cent for a chance), none under the first
                    const std::string key = "x1_lines|" + name;
                    grids[key] = std::move(fill);
                    GfsChart::ContourSet lines;
                    lines.key = key;
                    lines.interval = product->legendStep > 0 ? static_cast<double>(product->legendStep) : 10.0;
                    lines.base = lines.interval;
                    lines.minimum = lines.interval - 1e-6;
                    lines.title = name;
                    lines.color = QColor{150, 20, 20};
                    lines.width = 1.8;
                    // the SPC's outlook percentages and colors for a chance of a tornado (from 2) or of hail, wind and any severe (from 5), and a light grey line one step below (1 and 2); other chances keep a line at every 10
                    const bool tornado = otherChart.find("tor") != std::string::npos, severe = otherChart.find("hail") != std::string::npos || otherChart.find("wind") != std::string::npos
                        || otherChart.find("severe") != std::string::npos;
                    if (tornado || severe) {
                        if (tornado) {
                            lines.levels = {{1, QColor{170, 170, 170}}, {2, QColor{0, 139, 0}}, {5, QColor{139, 71, 38}}, {10, QColor{255, 200, 0}}, {15, QColor{255, 0, 0}}, {30, QColor{255, 0, 255}}, {45, QColor{145, 44, 238}}, {60, QColor{16, 78, 139}}};
                        } else {
                            lines.levels = {{2, QColor{170, 170, 170}}, {5, QColor{139, 71, 38}}, {15, QColor{255, 200, 0}}, {30, QColor{255, 0, 0}}, {45, QColor{255, 0, 255}}, {60, QColor{145, 44, 238}}};
                        }
                        lines.minimum = 0.0;
                    }
                    lines.uniform = true;
                    chart.contours.push_back(lines);
                    chart.label += " with " + other + " " + (product->label.empty() ? otherChart : product->label) + " (lines)";
                    return;
                }
                auto ramp = GfsChart::defaultRamp(*product, false);
                if (ramp.stops.size() >= 2) {   // translucent, the chart's own fill still read through it (a color already clear stays clear), and clear under the lowest sixth of the scale (the "from" of a ticked fill: the section 10 picker lets the person set it)
                    const double clearBelow = ramp.stops.front().first + (ramp.stops.back().first - ramp.stops.front().first) / 6.0;
                    for (auto& stop : ramp.stops) {
                        stop.second.setAlpha(stop.first < clearBelow ? 0 : std::min(stop.second.alpha(), 215));
                    }
                }
                const std::string key = "x1_fill|" + name;
                grids[key] = std::move(fill);
                chart.overlays.push_back({key, ramp});
                chart.label += " with " + other + " " + (product->label.empty() ? otherChart : product->label) + " (fill)";
                return;
            }
        }
        const bool noTime = problem.find("has no forecast") != std::string::npos || problem.find("could not") != std::string::npos;   // (short: the header cuts a long title; the reason goes to the log)
        chart.label += " [" + other + ": " + (noTime ? "no field for this time" : "not drawn") + "]";
        qWarning("cross fill %s %s not drawn: %s", other.c_str(), otherChart.c_str(), problem.c_str());
    }

    bool addOverlays(GfsRender::Session& session, GfsChart::Product& chart, GfsChart::Grids& grids, const std::string& model, const GfsData::Run& run, int hour, const std::vector<std::string>& others, bool keepFill, std::string& error) {
        if (chart.contours.empty()) {
            error = "this chart has no lines (heights, pressure) to put the other models' over; pick a chart with lines";
            return false;
        }
        static const char * const colors[] = {"#111111", "#d62728", "#1f77b4", "#2ca02c", "#9467bd"};
        auto start = QDateTime::fromString(QString::fromStdString(run.id()), "yyyyMMddHH");
        start.setTimeZone(QTimeZone::utc());
        const auto valid = start.addSecs(static_cast<qint64>(hour) * 3600);
        static const GfsClimate climate{UtilityGrib::gdalBinDir()};
        const auto own = chart.contours;   // every set of lines of the chart is drawn for each model: a model's sets share its color, the later ones dashed
        chart.contours.clear();
        for (size_t j = 0; j < own.size(); j++) {
            auto lines = own[j];
            lines.color = QColor{colors[0]};
            lines.colorBelow = QColor{};
            lines.title = model + ": " + lines.title;
            lines.width = std::max(lines.width, 1.6);
            lines.dashed = j > 0;
            chart.contours.push_back(lines);
        }
        std::string names = model;
        int index = 0;
        for (const auto& other : others) {
            index++;
            if (other == model || index >= 5) {
                continue;
            }
            const auto * product = GfsChart::product(chart.id, other);
            if (product == nullptr) {
                error = other + " has no chart " + chart.id;
                return false;
            }
            GfsChart::Grids loaded;
            GfsData::Run used;
            int usedHour = 0;
            if (!loadMatching(session, other, *product, start, valid, loaded, used, usedHour, error)) {
                return false;
            }
            if (product->derive) {
                product->derive(loaded, GfsChart::Context{usedHour, used, &climate, product->source});
            }
            int drawn = 0;
            for (size_t j = 0; j < product->contours.size(); j++) {
                auto lines = product->contours[j];
                if (loaded.find(lines.key) == loaded.end()) {
                    continue;
                }
                const std::string key = "overlay" + std::to_string(index) + "_" + std::to_string(j) + "_" + lines.key;
                grids[key] = loaded.at(lines.key);
                lines.key = key;
                lines.color = QColor{colors[std::min(index, 4)]};
                lines.colorBelow = QColor{};
                lines.title = other + " (" + used.cycle + "Z): " + product->contours[j].title;
                lines.labelled = false;
                lines.width = std::max(lines.width, 1.6);
                lines.highsAndLows = false;
                lines.dashed = j > 0;
                chart.contours.push_back(lines);
                drawn++;
            }
            if (drawn == 0) {
                error = other + "'s chart has no lines to compare";
                return false;
            }
            names += ", " + other;
        }
        if (!keepFill) {   // the lines alone, to be read (or with the first model's fill, barbs and streamlines under them)
            chart.fill = nullptr;
            chart.fillTitle.clear();
            chart.fillTitleFor = nullptr;
            chart.ramp.stops.clear();
            chart.overlays.clear();
            chart.barbU.clear();
            chart.barbV.clear();
            chart.streamU.clear();
            chart.streamV.clear();
            chart.pointValues.clear();
            chart.linesOnly = true;
        }
        chart.label = "Models compared: " + names + ", " + chart.label;
        return true;
    }
}

namespace {
    // The fields of other models a chart asks for (GfsChart::Product::extras) for the valid time of `run` + `hour`, each resampled onto the grid of the chart's first field. A model or an hour that cannot
    // be read is left out.
    void addExtras(GfsRender::Session& session, const GfsChart::Product& chart, const GfsData::Run& run, int hour, GfsChart::Grids& grids) {
        const GfsGrid::Grid * reference = nullptr;
        for (const auto& [key, grid] : grids) {
            if (!grid.empty()) {
                reference = &grid;
                break;
            }
        }
        if (reference == nullptr) {
            return;
        }
        auto start = QDateTime::fromString(QString::fromStdString(run.id()), "yyyyMMddHH");
        start.setTimeZone(QTimeZone::utc());
        const auto valid = start.addSecs(static_cast<qint64>(hour) * 3600);
        std::map<std::string, int> baseBack;   // a source's newest run that has the valid time: how many cycles back of the chart's run (the lagged extras count from it)
        for (const auto& extra : chart.extras) {
            auto gfs = data(session.folder(), extra.source);
            const auto * def = GfsModels::find(extra.source);
            const int step = extra.cycleStep > 0 ? extra.cycleStep : gfs.model().cycleHours;
            // the valid times wanted, and the key each is kept under: the chart's own, or one for each of the sample hours (a field read at several times of a day)
            std::vector<std::pair<std::string, QDateTime>> targets;
            if (extra.samples) {
                for (const int f : extra.samples(hour)) {
                    targets.push_back({extra.want.key + std::to_string(f), start.addSecs(static_cast<qint64>(f) * 3600)});
                }
            } else {
                targets.push_back({extra.want.key, valid});
            }
            for (const auto& [key, validAt] : targets) {
                const int first = extra.lag > 0 ? baseBack[extra.source] + extra.lag : 0, last = extra.lag > 0 ? first + 1 : extra.tries;
                for (int back = first; back < last; back++) {
                    const auto t = start.addSecs(-static_cast<qint64>(back) * step * 3600 - static_cast<qint64>(start.time().hour() % step) * 3600);
                    const GfsData::Run used{t.toString("yyyyMMdd").toStdString(), t.toString("HH").toStdString()};
                    const int h = static_cast<int>((validAt.toSecsSinceEpoch() - t.toSecsSinceEpoch()) / 3600);
                    bool offered = def == nullptr;
                    for (const auto& range : def ? def->hours : std::vector<GfsModels::Hours>{}) {
                        offered = offered || (h >= range.from && h <= range.to && (h - range.from) % range.step == 0);
                    }
                    GfsChart::Grids loaded;
                    std::string why;
                    auto want = extra.want;
                    want.key = key;
                    const auto tried = std::chrono::steady_clock::now();
                    const bool got = offered && gfs.load(used, {{h, want}}, loaded, why);
                    if (qEnvironmentVariableIsSet("WXQT_TIMING")) {
                        std::fprintf(stderr, "extra %s %s f%03d %s %.0f ms %s\n", extra.source.c_str(), used.id().c_str(), h, got ? "ok" : "no", std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - tried).count(), got ? "" : why.substr(0, 100).c_str());
                    }
                    if (!got) {
                        continue;
                    }
                    const auto found = loaded.find(key);
                    if (found == loaded.end() || found->second.empty()) {
                        continue;
                    }
                    grids[key] = GfsGrid::sampledOnto(found->second, *reference);
                    grids[key].run = used.date.substr(4, 2) + "-" + used.date.substr(6, 2) + " " + used.cycle + "z";
                    if (extra.lag == 0 && !extra.samples) {
                        baseBack[extra.source] = back;
                    }
                    break;
                }
            }
        }
    }

    // A field of every member of the pooled ensembles for the valid time of `run` + `hour`: each ensemble's own newest run at or before it (the others' hour moved to keep the valid time), the
    // members read, and every grid put on one 0.5 degree grid. A member that could not be read is left out (the others stand); an ensemble none of whose members were read is an error.
    bool pooledGrids(GfsRender::Session& session, const GfsChart::Product& chart, const GfsData::Run& run, int hour, GfsChart::Grids& grids, std::string& error) {
        auto start = QDateTime::fromString(QString::fromStdString(run.id()), "yyyyMMddHH");
        start.setTimeZone(QTimeZone::utc());
        const auto valid = start.addSecs(static_cast<qint64>(hour) * 3600);
        GfsGrid::Grid common;
        common.columns = 720;
        common.rows = 361;
        common.lon0 = 0.0;
        common.lat0 = 90.0;
        common.step = 0.5;
        std::string problems;
        std::vector<std::string> sources;
        for (const auto& member : GfsChart::poolMembers()) {
            if (std::find(sources.begin(), sources.end(), member.source) == sources.end()) {
                sources.push_back(member.source);
            }
        }
        for (const auto& source : sources) {
            if (!chart.pool.only.empty() && source != chart.pool.only) {
                continue;
            }
            auto gfs = data(session.folder(), source);
            const auto * def = GfsModels::find(source);
            const int step = gfs.model().cycleHours;
            bool done = false;
            std::string why;
            for (int back = 0; back < 3 && !done; back++) {
                const auto t = start.addSecs(-static_cast<qint64>(back) * step * 3600 - static_cast<qint64>((start.time().hour() % step)) * 3600);
                const GfsData::Run used{t.toString("yyyyMMdd").toStdString(), t.toString("HH").toStdString()};
                const int h = static_cast<int>((valid.toSecsSinceEpoch() - t.toSecsSinceEpoch()) / 3600);
                bool offered = def == nullptr;
                for (const auto& range : def ? def->hours : std::vector<GfsModels::Hours>{}) {
                    offered = offered || (h >= range.from && h <= range.to && (h - range.from) % range.step == 0);
                }
                if (!offered) {
                    why = source + " has no forecast for this valid time from its " + used.cycle + "Z run";
                    continue;
                }
                const auto toCommon = [&common] (const GfsGrid::Grid& grid) { return GfsGrid::sampledOnto(grid, common); };
                if (chart.pool.variable == "APCP") {   // precipitation: each member's amount in the period ending at the valid time, or its total since the start of its run
                    const int period = chart.pool.periodHours;
                    const auto read = [&] (int at, const std::string& forecast, std::map<std::string, GfsGrid::Grid>& out) {   // tag -> the member's field at the hour, on the common grid
                        std::vector<GfsData::Need> needs;
                        for (const auto& member : GfsChart::poolMembers()) {
                            if (member.source == source) {
                                needs.push_back({at, GfsData::Want{"p" + member.tag, "APCP", "surface", forecast, "", member.stat}});
                            }
                        }
                        GfsChart::Grids loaded;
                        if (!gfs.load(used, needs, loaded, why)) {
                            return false;
                        }
                        for (const auto& member : GfsChart::poolMembers()) {
                            const auto found = loaded.find("p" + member.tag);
                            if (member.source == source && found != loaded.end() && !found->second.values.empty()) {
                                out[member.tag] = toCommon(found->second);
                            }
                        }
                        return true;
                    };
                    std::map<std::string, GfsGrid::Grid> amount;
                    bool ok = true;
                    if (source == "GEFS") {   // the members' precipitation is in pieces of 6 hours: the amount is the sum of those in the period (all of them for a total)
                        const int from = period > 0 ? std::max(0, h - period) : 0;
                        for (int end = h; end > from && ok; end -= 6) {
                            std::map<std::string, GfsGrid::Grid> piece;
                            ok = read(end, std::to_string(end - 6) + "-" + std::to_string(end) + " hour acc fcst", piece);
                            for (auto& [tag, grid] : piece) {
                                auto& total = amount[tag];
                                if (total.values.empty()) {
                                    total = std::move(grid);
                                } else {
                                    for (size_t i = 0; i < total.values.size(); i++) {
                                        total.values[i] += grid.values[i];
                                    }
                                }
                            }
                        }
                    } else {   // a running total since the start of the run: the amount is its difference from the total at the start of the period
                        const auto forecastAt = [&source] (int at) { return source == "GEPS" ? std::string{"0-*"} : "0-" + std::to_string(at) + " hour acc fcst"; };
                        ok = read(h, forecastAt(h), amount);
                        if (ok && period > 0 && h - period > 0) {
                            std::map<std::string, GfsGrid::Grid> before;
                            ok = read(h - period, forecastAt(h - period), before);
                            for (auto& [tag, grid] : amount) {
                                const auto found = before.find(tag);
                                if (found != before.end()) {
                                    for (size_t i = 0; i < grid.values.size(); i++) {
                                        grid.values[i] -= found->second.values[i];
                                    }
                                }
                            }
                        }
                    }
                    if (!ok || amount.empty()) {
                        continue;
                    }
                    for (auto& [tag, grid] : amount) {
                        grids[chart.pool.prefix + tag] = std::move(grid);
                    }
                    done = true;
                    continue;
                }
                std::vector<GfsData::Need> needs;
                for (const auto& member : GfsChart::poolMembers()) {
                    if (member.source == source) {
                        needs.push_back({h, GfsData::Want{chart.pool.prefix + member.tag, chart.pool.variable, chart.pool.level, source == "GEPS" ? std::string{} : std::to_string(h) + " hour fcst", "", member.stat}});
                    }
                }
                GfsChart::Grids loaded;
                if (!gfs.load(used, needs, loaded, why)) {
                    continue;
                }
                for (auto& [key, grid] : loaded) {
                    if (grid.values.empty()) {
                        continue;
                    }
                    grids[key] = GfsGrid::sampledOnto(grid, common);
                }
                done = true;
            }
            if (!done) {
                problems += (problems.empty() ? "" : "; ") + (why.empty() ? source + " could not be read" : why);
            }
        }
        if (grids.empty()) {
            error = problems.empty() ? "no ensemble could be read" : problems;
            return false;
        }
        return true;
    }
}

namespace {

// A chart made from the chart's fill: the largest value over a list of hours, the change since the run some hours earlier, or the difference from another model's chart at the same valid time. The
// fill and its color scale go to `options` (fillOverride, overrideRamp, overrideNote); false, with `error`, when the other fields cannot be had.
bool applyVariant(GfsRender::Session& session, GfsData& gfs, const std::string& model, const GfsChart::Product * product, const GfsChart::Grids& grids, const GfsData::Run& run, int hour,
                  const GfsRender::Variant& variant, const GfsClimate& climate, GfsChart::Options& options, std::string& error) {
    const auto now = GfsChart::fillOf(*product, grids, run, hour, &climate);
    auto note = std::string{};
    if (variant.kind == GfsRender::Variant::Kind::Max) {
        auto best = now;
        int first = hour, last = hour, used = 1;
        for (const int h : variant.hours) {
            if (h == hour) {
                continue;
            }
            GfsChart::Grids more;
            std::string again;
            bool ok = gfs.load(run, GfsChart::needs(*product, h), more, again);
            if (!ok) {
                const auto pieces = GfsChart::fallbackNeeds(*product, h);
                more.clear();
                ok = !pieces.empty() && gfs.load(run, pieces, more, again);
            }
            if (!ok) {
                continue;
            }
            const auto g = GfsChart::fillOf(*product, more, run, h, &climate);
            if (g.values.size() != best.values.size()) {
                continue;
            }
            for (size_t i = 0; i < best.values.size(); i++) {
                if (std::isnan(best.values[i]) || (!std::isnan(g.values[i]) && g.values[i] > best.values[i])) {
                    best.values[i] = g.values[i];
                }
            }
            first = std::min(first, h);
            last = std::max(last, h);
            used++;
        }
        note = "Maximum of " + std::to_string(used) + " hours (" + std::to_string(first) + "-" + std::to_string(last) + ")";
        options.fillOverride = best;
        options.overrideQuantity = product->quantity;
    } else {
        GfsGrid::Grid then;
        std::string againLabel;
        if (variant.kind == GfsRender::Variant::Kind::Difference) {   // this model's chart minus another model's at the same valid time (the other's run of the same time or the nearest before it)
            const auto& other = variant.otherModel;
            const auto * otherProduct = GfsChart::product(product->id, other);
            if (otherProduct == nullptr) {
                error = other + " has no chart " + product->id;
                return false;
            }
            auto otherData = data(session.folder(), other);
            auto start = QDateTime::fromString(QString::fromStdString(run.id()), "yyyyMMddHH");
            start.setTimeZone(QTimeZone::utc());
            const auto valid = start.addSecs(static_cast<qint64>(hour) * 3600);
            GfsData::Run newest;
            if (variant.otherRun.size() != 10 && !newestRun(otherData, newest)) {
                error = "could not find a " + other + " run";
                return false;
            }
            if (variant.otherRun.size() == 10) {
                newest = {variant.otherRun.substr(0, 8), variant.otherRun.substr(8, 2)};
            }
            auto newestTime = QDateTime::fromString(QString::fromStdString(newest.id()), "yyyyMMddHH");
            newestTime.setTimeZone(QTimeZone::utc());
            auto t = std::min(start, newestTime);
            const int step = std::max(1, otherData.model().cycleHours);
            while (t.time().hour() % step != 0) {
                t = t.addSecs(-3600);
            }
            const auto * otherDef = GfsModels::find(other);
            GfsChart::Grids loaded;
            GfsData::Run used;
            int usedHour = 0;
            std::string why;
            bool ok = false;
            if (variant.otherRun.size() == 10) {   // that very run
                t = QDateTime::fromString(QString::fromStdString(variant.otherRun), "yyyyMMddHH");
                t.setTimeZone(QTimeZone::utc());
            }
            for (int back = 0; back < (variant.otherRun.size() == 10 ? 1 : 3) && !ok; back++, t = t.addSecs(-static_cast<qint64>(step) * 3600)) {
                const int h = static_cast<int>((valid.toSecsSinceEpoch() - t.toSecsSinceEpoch()) / 3600);
                bool offered = otherDef == nullptr;
                for (const auto& range : otherDef ? otherDef->hours : std::vector<GfsModels::Hours>{}) {
                    offered = offered || (h >= range.from && h <= range.to && (h - range.from) % range.step == 0);
                }
                if (!offered || h < 0) {
                    why = other + " has no forecast for " + valid.toString("ddd HH").toStdString() + "Z from its " + t.toString("HH").toStdString() + "Z run";
                    continue;
                }
                used = {t.toString("yyyyMMdd").toStdString(), t.toString("HH").toStdString()};
                usedHour = h;
                loaded.clear();
                ok = otherData.load(used, GfsChart::needs(*otherProduct, h), loaded, why);
            }
            if (!ok) {
                error = why.empty() ? other + " could not be read" : why;
                return false;
            }
            if (otherProduct->derive) {
                otherProduct->derive(loaded, GfsChart::Context{usedHour, used, &climate, otherProduct->source});
            }
            const auto other2 = GfsChart::fillOf(*otherProduct, loaded, used, usedHour, &climate);
            if (other2.values.empty() || now.values.empty()) {
                error = "no field to compare";
                return false;
            }
            if (other2.columns == now.columns && other2.rows == now.rows && other2.lon0 == now.lon0 && other2.lat0 == now.lat0 && other2.step == now.step) {
                then = other2;
            } else {   // another grid: the other model's values taken at this one's points
                then = GfsGrid::sampledOnto(other2, now);
            }
            againLabel = other + " (" + used.date.substr(4, 4) + " " + used.cycle + "Z)";
        } else {
            auto t = QDateTime::fromString(QString::fromStdString(run.id()), "yyyyMMddHH");
            t.setTimeZone(QTimeZone::utc());
            t = t.addSecs(-static_cast<qint64>(variant.hoursBack) * 3600);
            const GfsData::Run earlier{t.toString("yyyyMMdd").toStdString(), t.toString("HH").toStdString()};
            GfsChart::Grids before;
            std::string again;
            if (!gfs.load(earlier, GfsChart::needs(*product, hour + variant.hoursBack), before, again)) {
                error = "the run " + std::to_string(variant.hoursBack) + " hours earlier is not available for this hour";
                return false;
            }
            then = GfsChart::fillOf(*product, before, earlier, hour + variant.hoursBack, &climate);
        }
        if (then.values.size() != now.values.size() || now.values.empty()) {
            error = "the earlier run is on another grid";
            return false;
        }
        auto delta = now;
        // reflectivity: below 0 dBZ is clear air, which some models write as -30 or less (and the radar as nothing): both count as 0
        const bool reflectivity = variant.kind == GfsRender::Variant::Kind::Difference && product->fillTitle.find("eflectivity") != std::string::npos;
        for (size_t i = 0; i < delta.values.size(); i++) {
            delta.values[i] = reflectivity ? std::max(now.values[i], 0.0f) - std::max(then.values[i], 0.0f) : now.values[i] - then.values[i];   // NaN where either is missing
        }
        std::string unit;
        delta = GfsChart::deltaInUserUnits(delta, product->quantity, options.fahrenheit, unit);
        std::vector<float> magnitudes;
        for (size_t i = 0; i < delta.values.size(); i += 7) {
            if (!std::isnan(delta.values[i])) {
                magnitudes.push_back(std::abs(delta.values[i]));
            }
        }
        std::sort(magnitudes.begin(), magnitudes.end());
        double m = magnitudes.empty() ? 1.0 : magnitudes[static_cast<size_t>(magnitudes.size() * 0.98)];
        m = m > 100 ? std::round(m / 10) * 10 : m > 10 ? std::round(m) : m > 1 ? std::round(m * 2) / 2 : std::max(0.1, std::round(m * 10) / 10);
        options.overrideRamp = {{{-m, QColor{"#2b5fbf"}}, {-m / 2, QColor{"#8fb6e8"}}, {-m / 8, QColor{"#f1f4f8"}}, {m / 8, QColor{"#f1f4f8"}}, {m / 2, QColor{"#f0a08a"}}, {m, QColor{"#c0392b"}}}};
        options.fillOverride = delta;
        options.overrideQuantity = GfsChart::Quantity::Other;
        note = (variant.kind == GfsRender::Variant::Kind::Difference ? model + " minus " + againLabel : "Change since the run " + std::to_string(variant.hoursBack) + " h earlier") + (unit.empty() ? "" : " (" + unit + ")");
    }
    options.overrideNote = note;
    return true;
}

}  // namespace

GfsRender::OptionPrefs GfsRender::OptionPrefs::read() {
    OptionPrefs prefs;
    prefs.ticks = Utility::readPref("MODEL_TICKS", "local");
    prefs.placeMark = Utility::readPref("MODEL_PLACE_MARK", "true").compare(0, 1, "t") == 0;   // the model screen's "Mark the place"
    prefs.maxMark = Utility::readPref("MODEL_MAX_MARK", "false").compare(0, 1, "t") == 0;   // "Mark the maximum"
    prefs.magColors = Utility::readPref("MAG_COLORS", "true").compare(0, 1, "t") == 0;   // the settings switch: the model guidance site's color bands
    prefs.windRadii = Utility::readPref("HAFS_RADII", "true").compare(0, 1, "t") == 0;   // the quadrant wind field toggle of the hurricane model screen
    prefs.fahrenheit = UIPreferences::unitsF;
    prefs.outlineArea = Utility::readPref("MODEL_OUTLINE_AREA", "true").compare(0, 1, "t") == 0;
    return prefs;
}

bool GfsRender::newestForValidTime(const std::string& model, GfsData::Run& run, const std::string& validTime, int& hour, std::string& error) {
    const auto * def = GfsModels::find(model);
    const int step = def != nullptr ? def->source("").cycleHours : 0;
    const auto newest = run;
    std::string first;
    for (int back = 0; back == 0 || (step > 0 && step <= 3 && back < 12); back += std::max(1, step)) {
        auto t = QDateTime::fromString(QString::fromStdString(newest.id()), "yyyyMMddHH");
        t.setTimeZone(QTimeZone::utc());
        t = t.addSecs(-3600LL * back);
        GfsData::Run tried = back == 0 ? newest : GfsData::Run{t.toString("yyyyMMdd").toStdString(), t.toString("HH").toStdString()};
        int at = 0;
        std::string why;
        if (hourForValidTime(model, tried, validTime, at, why)) {
            const int last = def != nullptr && def->runLength ? def->runLength(std::atoi(tried.cycle.c_str())) : -1;
            if (last < 0 || at <= last) {
                run = tried;
                hour = at;
                return true;
            }
            why = model + "'s " + tried.id() + " run ends at F" + std::to_string(last) + ".";
        }
        if (back == 0) {
            first = why;
        }
    }
    error = first;
    return false;
}

GfsChart::Options GfsRender::chartOptions(const OptionPrefs& prefs, const std::string& sectorId, double localLat, double localLon, const std::string& localName, const Variant& variant, GfsChart::Probe * probe, GfsChart::Probe * bareProbe) {
    GfsChart::Options options;
    options.markMax = prefs.maxMark;
    options.fillFade = variant.fadeFill && !variant.crossModel.empty() && variant.crossChart.size() > 6 && variant.crossChart.compare(variant.crossChart.size() - 6, 6, "@lines") != 0 ? 0.3 : 1.0;   // (lines over the fill leave it as it is)
    {   // latitude / longitude marks: always on an area round a saved location, and on every chart when the settings pref says "all"
        const bool isLocal = sectorId.compare(0, 6, "LOCAL:") == 0;
        options.ticks = prefs.ticks == "all" || (isLocal && prefs.ticks != "off");
        if (isLocal && prefs.placeMark) {   // the ring and the name
            options.hasMarker = true;
            options.markerLat = localLat;
            options.markerLon = localLon;
            options.markerName = localName;
        }
    }
    options.fahrenheit = prefs.fahrenheit;
    options.magColors = prefs.magColors;
    options.probe = probe != nullptr ? probe : (variant.bare ? bareProbe : nullptr);
    options.fillOut = variant.fillOut;
    options.rampOut = variant.rampOut;
    options.windUOut = variant.windUOut;
    options.windVOut = variant.windVOut;
    options.contoursOut = variant.contoursOut;
    options.noBarbs = variant.noBarbs;
    options.vectorOut = variant.vectorOut;
    options.timesOut = variant.timesOut;
    if (variant.bare) {
        options.hasMarker = false;
        options.ticks = false;
    }
    if (variant.width > 0) {
        options.width = variant.width;
    }
    options.scale = variant.scale;
    options.legendFit = variant.legendFit;
    options.legendRange = variant.legendRange;
    options.legendLow = variant.legendLow;
    options.legendHigh = variant.legendHigh;
    options.windRadii = prefs.windRadii;
    return options;
}

GfsData::Run GfsRender::runForCycle(const GfsData::Run& newest, const std::string& wanted, int cycleHours) {
    // the newest run stepped back, a cycle at a time, to the one at the hour asked for (an earlier cycle of the screen's choice)
    auto t = QDateTime::fromString(QString::fromStdString(newest.id()), "yyyyMMddHH");
    t.setTimeZone(QTimeZone::utc());
    const int step = std::max(1, cycleHours);
    for (int back = 0; back < 24 / step && t.toString("HH").toStdString() != wanted; back++) {
        t = t.addSecs(-static_cast<qint64>(step) * 3600);
    }
    return {t.toString("yyyyMMdd").toStdString(), t.toString("HH").toStdString()};
}

bool GfsRender::hourForValidTime(const std::string& model, GfsData::Run& run, const std::string& validTime, int& hour, std::string& error) {
    const auto * modelDef = GfsModels::find(model);
    if (modelDef != nullptr && modelDef->hourlyRuns && modelDef->hours.size() == 1 && modelDef->hours.front().to == 0 && validTime.size() == 10) {
        run = {validTime.substr(0, 8), validTime.substr(8, 2)};   // an analysis is its own hour: the run of that time
    }
    auto start = QDateTime::fromString(QString::fromStdString(run.id()), "yyyyMMddHH");
    auto valid = QDateTime::fromString(QString::fromStdString(validTime), "yyyyMMddHH");
    start.setTimeZone(QTimeZone::utc());   // both are UTC: no daylight saving between them
    valid.setTimeZone(QTimeZone::utc());
    const auto seconds = start.secsTo(valid);
    const auto label = valid.toString("ddd HH").toStdString() + "Z";
    if (!start.isValid() || !valid.isValid() || seconds < 0 || seconds % 3600 != 0) {
        error = model + " has no forecast for " + label + " (its newest run, " + run.id() + ", " + (seconds < 0 ? "starts after it)" : "does not reach it)");
        return false;
    }
    hour = static_cast<int>(seconds / 3600);
    bool offered = modelDef == nullptr;
    for (const auto& range : modelDef ? modelDef->hours : std::vector<GfsModels::Hours>{}) {
        offered = offered || (hour >= range.from && hour <= range.to && (hour - range.from) % range.step == 0);
    }
    if (!offered) {
        error = model + " does not make an F" + std::to_string(hour) + " forecast for " + label + " from its " + run.id() + " run.";
        return false;
    }
    return true;
}

namespace {
    // The polar views of the model screen ("NPOLE": the pole to 30 N, "SPOLE": to 30 S): the chart's fill, lines and barbs painted from the pole (the master map's polar projection, WorldRender) with
    // the screen's own title lines and a color bar, instead of the flat box the other areas are. The chart is drawn on the whole world first (its grids are handed over, not a picture), so any
    // chart of any model that draws has its polar view. Empty bytes with the reason in `error` when it could not be drawn.
    QByteArray polarPng(GfsRender::Session& session, const std::string& model, const std::string& param, bool north, const std::string& cycle, int hour, std::string& error, GfsChart::Probe * outProbe, const GfsRender::Variant& variant) {
        WorldRender::Source source;
        source.model = model;
        source.km = 0.0;
        GfsRender::Variant plain = variant;   // (the chart as the screen has it, but handed over as grids)
        plain.imageReady = nullptr;   // (its picture is not the one asked for)
        plain.imageOnly = false;
        plain.fillOut = &source.grid;
        plain.rampOut = &source.ramp;
        plain.windUOut = &source.windU;
        plain.windVOut = &source.windV;
        plain.contoursOut = &source.contours;
        GfsRender::png(session, model, param, "GLOBAL", cycle, hour, {}, error, nullptr, plain);
        if (source.grid.empty()) {
            if (error.empty()) {
                error = "the chart could not be drawn for the polar view";
            }
            return {};
        }
        std::string runId = cycle;
        if (runId.size() != 10) {   // ("", "latest", "12Z"): the newest run
            std::string newest, date;
            if (GfsRender::latestCycle(model, newest, "", &date) && newest.size() >= 2) {
                runId = date + newest.substr(0, 2);
            }
        }
        source.run = runId;
        source.hour = hour;
        GlobeMapView::setPolarFrame(30.0, false);   // the pole to 30 degrees: a circle
        const int width = std::max(500, static_cast<int>(std::lround((variant.width > 0 ? variant.width : 900) * variant.scale)));
        const auto world = WorldRender::renderWorld({source}, static_cast<int>(north ? GlobeMapView::Projection::PolarNorth : GlobeMapView::Projection::PolarSouth), 0.0, width, nullptr, true);
        if (world.isNull()) {
            error = "the polar view could not be painted";
            return {};
        }
        const auto * product = GfsChart::product(param, model);
        const auto * def = GfsModels::find(model);
        const int headerHeight = 44, legendHeight = 58;
        // the hover: the fields of the chart on the pole's box (a small picture of it, the part that is read, bare) with the picture's own geometry in place of the box's
        GfsChart::Probe probe;
        {
            GfsRender::Variant forProbe = variant;
            forProbe.imageReady = nullptr;   // (a small picture made for its read-out only)
            forProbe.imageOnly = false;
            forProbe.bare = true;
            forProbe.width = 400;
            forProbe.scale = 1.0;
            std::string ignored;
            GfsRender::png(session, model, param, north ? "NPOLE-BOX" : "SPOLE-BOX", runId, hour, {}, ignored, &probe, forProbe);
            double halfW = 0.0, halfH = 0.0;
            GlobeMapView::extent(north ? GlobeMapView::Projection::PolarNorth : GlobeMapView::Projection::PolarSouth, halfW, halfH);
            probe.polar = north ? 1 : -1;
            probe.polarUnits = world.width() / (2.0 * halfW);
            probe.areaLeft = 0;
            probe.areaTop = headerHeight;
            probe.areaWidth = world.width();
            probe.areaHeight = world.height();
            probe.imageWidth = world.width();
            probe.imageHeight = headerHeight + world.height() + legendHeight;
        }
        QImage out{world.width(), headerHeight + world.height() + legendHeight, QImage::Format_ARGB32};
        out.fill(Qt::white);
        QPainter p{&out};
        p.setRenderHint(QPainter::Antialiasing, true);
        QFont bold = p.font();
        bold.setBold(true);
        bold.setPixelSize(17);
        p.setFont(bold);
        p.setPen(Qt::black);
        const QString title = QString::fromStdString(model + "  " + (product != nullptr ? product->label : param)) + (north ? "  (north pole to 30 N)" : "  (south pole to 30 S)");
        p.drawText(QRect{6, 3, out.width() - 12, 22}, Qt::AlignLeft | Qt::AlignVCenter, title);
        QFont plainFont = p.font();
        plainFont.setBold(false);
        plainFont.setPixelSize(13);
        p.setFont(plainFont);
        QString when = "Run " + QString::fromStdString(runId.size() == 10 ? runId.substr(0, 4) + "-" + runId.substr(4, 2) + "-" + runId.substr(6, 2) + " " + runId.substr(8, 2) + "Z" : runId) + "   F" + QString::number(hour).rightJustified(3, '0');
        auto valid = QDateTime::fromString(QString::fromStdString(runId), "yyyyMMddHH");
        if (valid.isValid()) {
            valid.setTimeZone(QTimeZone::utc());
            when += "   Valid " + valid.addSecs(3600LL * hour).toString("ddd yyyy-MM-dd HH") + "Z";
        }
        p.drawText(QRect{6, 24, out.width() - 12, 18}, Qt::AlignLeft | Qt::AlignVCenter, when);
        p.drawImage(0, headerHeight, world);
        // the color bar: the ramp's own stops from end to end, with the numbers in the units the screen shows
        const int barLeft = 14, barWidth = out.width() - 28, barTop = headerHeight + world.height() + 6;
        const auto& stops = source.ramp.stops;
        if (stops.size() >= 2) {
            const double low = stops.front().first, high = stops.back().first;
            for (int x = 0; x < barWidth; x++) {
                const double v = low + (high - low) * x / std::max(1, barWidth - 1);
                p.setPen(QColor::fromRgba(source.ramp.at(v) | 0xff000000u));
                p.drawLine(barLeft + x, barTop, barLeft + x, barTop + 14);
            }
            p.setPen(QColor{80, 80, 80});
            p.drawRect(barLeft, barTop, barWidth, 14);
            const auto * field = probe.fields.empty() ? nullptr : &probe.fields.front();   // (a picture handed over as grids has no probe: the numbers are the ramp's own, which the chart's own fill title names)
            p.setPen(Qt::black);
            const int ticks = 6;
            for (int t = 0; t <= ticks; t++) {
                const double v = low + (high - low) * t / ticks;
                double shown = field != nullptr ? v * field->scale : v;
                if (field != nullptr && field->convert) {
                    shown = GfsChart::shownValue(field->quantity, shown, probe.us);
                }
                const int x = barLeft + barWidth * t / ticks;
                p.drawLine(x, barTop + 14, x, barTop + 18);
                const QString text = QString::number(shown, 'f', std::abs(shown) < 10 && shown != std::round(shown) ? 1 : 0);
                p.drawText(QRect{x - 40, barTop + 18, 80, 14}, Qt::AlignHCenter | Qt::AlignTop, text);
            }
            const std::string fillTitle = !probe.fields.empty() ? probe.fields.front().label : (product == nullptr ? std::string{} : (product->fillTitleFor ? product->fillTitleFor(hour) : product->fillTitle));
            p.drawText(QRect{barLeft, barTop + 32, barWidth - 160, 16}, Qt::AlignLeft | Qt::AlignVCenter, QString::fromStdString(fillTitle));
        }
        p.setPen(QColor{110, 110, 110});
        QFont small = plainFont;
        small.setPixelSize(11);
        p.setFont(small);
        p.drawText(QRect{out.width() - 400, barTop + 32, 394, 16}, Qt::AlignRight | Qt::AlignVCenter, QString::fromStdString(def != nullptr ? "Data: " + def->label : std::string{}));
        p.end();
        if (outProbe != nullptr) {
            *outProbe = std::move(probe);
        }
        QByteArray bytes;
        QBuffer buffer{&bytes};
        buffer.open(QIODevice::WriteOnly);
        out.save(&buffer, "PNG");
        return bytes;
    }
}

QByteArray GfsRender::png(Session& session, const std::string& model, const std::string& param, const std::string& sectorId, const std::string& cycle, int hour, const std::vector<std::string>& overlays, std::string& error, GfsChart::Probe * probe, const Variant& variant) {
    if ((sectorId == "NPOLE" || sectorId == "SPOLE") && variant.fillOut == nullptr) {   // the polar views: the pole's own projection (polarPng above)
        return polarPng(session, model, param, sectorId == "NPOLE", cycle, hour, error, probe, variant);
    }
    auto stageAt = std::chrono::steady_clock::now();
    const auto stage = [&variant, &stageAt] (const char * what) {   // (the chart benchmark: Variant::timesOut)
        if (variant.timesOut != nullptr) {
            const auto now = std::chrono::steady_clock::now();
            (*variant.timesOut)[what] += std::chrono::duration<double, std::milli>(now - stageAt).count();
            stageAt = now;
        }
    };
    try {   // a chart that cannot be made yet (the standard deviations still being worked out) says why
    const auto * base = GfsChart::product(param, model);
    auto sector = GfsChart::sector(sectorId);
    GfsChart::Sector storm;   // the hurricane model's grid follows the storm: the chart is its whole grid
    const std::string stormId = isHafs(model) ? sectorId : std::string{};
    if (isHafs(model)) {
        sector = &storm;
    }
    GfsChart::Sector local;   // an area round a saved location: its kilometers, placed inside what the model covers
    double localLat = 0, localLon = 0, localKm = 0;
    std::string localName;
    if (!isHafs(model) && GfsChart::parseLocalId(sectorId, localLat, localLon, localKm, localName)) {
        double west = -180.0, south = -85.0, east = 180.0, north = 85.0;
        if (const auto * def = GfsModels::find(model)) {
            const auto source = def->source("");
            if (source.warp.enabled) {
                west = source.warp.west;
                south = source.warp.south;
                east = source.warp.east;
                north = source.warp.north;
            }
        }
        if (localLon > 180.0) {
            localLon -= 360.0;
        }
        local = GfsChart::localSector(sectorId, west, south, east, north);
        sector = &local;
    }
    GfsChart::Sector area;   // "AREA": the box the model's data fills (its warp box for the first fetch, then the extent of the data as loaded)
    const bool areaView = sectorId == "AREA" && GfsChart::regionalModel(model);
    if (areaView) {
        const auto warp = GfsModels::find(model)->source("").warp;
        area = GfsChart::Sector{"AREA", warp.west, warp.south, warp.east, warp.north};
        sector = &area;
    }
    GfsChart::Sector boxed;   // the exact view of the scrollable map
    if (!isHafs(model) && GfsChart::parseBoxId(sectorId, boxed)) {
        sector = &boxed;
    }
    auto composed = base ? GfsChart::compose(*base, overlays) : GfsChart::Product{};   // the chart with what was ticked onto it
    const auto * product = base ? &composed : nullptr;   // the member and the standard deviations are applied below, once the run is known (SPC REFS names its members by run)
    if (!product || !sector) {
        error = "no " + model + " chart for " + param + " " + sectorId;
        return {};
    }
    if (UtilityGrib::gdalBinDir().empty()) {
        error = "GDAL not found - install the 'gdal' package";
        return {};
    }
    auto gfs = data(session.folder(), model, stormId);
    if (!isHafs(model) && sector->east > sector->west && sector->west >= -180.0 && sector->east <= 180.0 && Utility::readPref("MODEL_BOX", "true").compare(0, 1, "t") == 0) {
        // a region: only its box (a few more degrees round it for the lines and the barbs at its edge) of each field is fetched, when the model's server can cut one; whole numbers, so that the
        // views of nearby regions share what was fetched
        GfsData::Box box{std::max(-180.0, std::floor(sector->west) - 3.0), std::max(-90.0, std::floor(sector->south) - 3.0), std::min(180.0, std::ceil(sector->east) + 3.0), std::min(90.0, std::ceil(sector->north) + 3.0)};
        if (box.east - box.west <= 130.0 && box.north - box.south <= 75.0) {
            gfs.setBox(box);
        }
    }
    // the newest published run; an earlier cycle of the screen's choice is that run stepped back to it
    GfsData::Run run;
    const bool exact = cycle.size() == 10 && std::all_of(cycle.begin(), cycle.end(), [] (char c) { return std::isdigit(static_cast<unsigned char>(c)); });   // yyyyMMddHH: that very run
    if (!exact && !newestRun(gfs, run, stormId)) {   // (an archive that stops years ago has no newest run: the run asked for is read as it is)
        error = "could not find a " + model + " run on its server." + alternateHint(model);
        return {};
    }
    if (exact) {
        run = {cycle.substr(0, 8), cycle.substr(8, 2)};
    }
    const auto wanted = cycle.size() >= 2 ? cycle.substr(0, 2) : run.cycle;
    if (!exact && gfs.model().wrf.enabled && wanted.size() == 2 && std::isdigit(static_cast<unsigned char>(wanted[0]))) {   // a model made on this computer: its newest run at that hour (the hours of its runs are not regular)
        const auto found = GfsData::wrfRunsIn(gfs.model().wrf.folders);
        for (auto it = found.rbegin(); it != found.rend(); ++it) {
            if (it->id.compare(8, 2, wanted) == 0) {
                run = {it->id.substr(0, 8), it->id.substr(8, 2)};
                break;
            }
        }
    } else if (!exact && wanted != run.cycle && wanted.size() == 2 && std::isdigit(static_cast<unsigned char>(wanted[0]))) {
        run = runForCycle(run, wanted, gfs.model().cycleHours);
    }
    GfsChart::Grids grids;
    if (!variant.validTime.empty() && !(cycle.empty() ? newestForValidTime(model, run, variant.validTime, hour, error) : hourForValidTime(model, run, variant.validTime, hour, error))) {   // by the clock: the hour of the run used that is this valid time
        return {};
    }
    if (base && !variant.member.empty()) {
        if (model == "SPCREFS") {
            SpcRefsLoader::readMemberNames(run);   // the chart's title names the member, as its run's store does
        }
        composed = GfsChart::withMember(composed, variant.member, run.id());
    }
    if (base && variant.standardDeviations) {
        composed = GfsChart::withStandardDeviations(composed);
    }
    if (base && !variant.poolOnly.empty()) {
        composed = GfsChart::withPoolOnly(composed, variant.poolOnly);
    }
    const auto * timing = GfsModels::find(model);
    const bool quarter = timing != nullptr && timing->quarterAnalysis;
    if (quarter) {
        hour = 0;
        composed.analysisMinutes = variant.minutes;
    }
    const auto needsAt = [&] (std::vector<GfsData::Need> needs) {
        return quarter ? analysisNeeds(std::move(needs), variant.minutes) : variant.minutes > 0 ? subhourlyNeeds(std::move(needs), variant.minutes) : needs;
    };
    stage("find run");
    bool loaded = product->pool.active() ? pooledGrids(session, *product, run, hour, grids, error) : gfs.load(run, needsAt(GfsChart::needs(*product, hour)), grids, error);
    stage("read data");
    if (!loaded) {   // the same run's 1 hour pieces, if the product has them (the first 36 hours)
        const auto pieces = needsAt(GfsChart::fallbackNeeds(*product, hour));
        std::string again;
        grids.clear();
        loaded = !pieces.empty() && gfs.load(run, pieces, grids, again);
        if (loaded) {
            error.clear();
        }
    }
    if (!loaded) {
        // the blend's runs that are not at 00, 06, 12 or 18Z carry only the 1 hour amounts and fewer fields: the newest of the main runs has the rest, with the forecast hour moved to
        // keep the same valid time
        const auto * def = GfsModels::find(model);
        const auto missing = def ? def->onMissing : GfsModels::Missing::Nothing;
        if (missing == GfsModels::Missing::PreviousCycle) {   // the cycle before, six hours further on, has the same valid time (the hurricane model's waves come out after the rest)
            auto t = QDateTime::fromString(QString::fromStdString(run.id()), "yyyyMMddHH");
            t.setTimeZone(QTimeZone::utc());
            t = t.addSecs(-6 * 3600);
            const GfsData::Run earlier{t.toString("yyyyMMdd").toStdString(), t.toString("HH").toStdString()};
            grids.clear();
            std::string again;
            if (!gfs.load(earlier, GfsChart::needs(*product, hour + 6), grids, again)) {
                return {};   // the first reason stands
            }
            run = earlier;
            hour += 6;
            error.clear();
        } else if (missing == GfsModels::Missing::PreviousRun) {   // the newest run is still being posted: the runs before it have the same valid time, the hour moved on
            const int step = gfs.model().cycleHours;
            bool found = false;
            for (int back = 1; back <= 3 && !found; back++) {
                auto t = QDateTime::fromString(QString::fromStdString(run.id()), "yyyyMMddHH");
                t.setTimeZone(QTimeZone::utc());
                t = t.addSecs(-static_cast<qint64>(back) * step * 3600);
                const GfsData::Run earlier{t.toString("yyyyMMdd").toStdString(), t.toString("HH").toStdString()};
                grids.clear();
                std::string again;
                if (gfs.load(earlier, GfsChart::needs(*product, hour + back * step), grids, again)) {
                    run = earlier;
                    hour += back * step;
                    error.clear();
                    found = true;
                }
            }
            if (!found) {
                return {};   // the first reason stands
            }
        } else if (missing == GfsModels::Missing::MainRun) {   // a run between the main ones has fewer fields: the newest main run has the rest, the hour moved to keep the valid time
            const int cycle = std::atoi(run.cycle.c_str());
            if (cycle % 6 == 0) {
                return {};
            }
            const int earlier = cycle % 6;
            auto alternative = run;
            alternative.cycle = (cycle - earlier < 10 ? "0" : "") + std::to_string(cycle - earlier);
            grids.clear();
            std::string again;
            if (!gfs.load(alternative, GfsChart::needs(*product, hour + earlier), grids, again)) {
                return {};   // the first reason stands
            }
            run = alternative;
            hour += earlier;
            error.clear();
        } else {
            return {};
        }
    }
    if (isHafs(model)) {   // the extent of the grid of the first field
        for (const auto& need : GfsChart::needs(*product, hour)) {
            const auto found = grids.find(need.want.key);
            if (found != grids.end() && !found->second.empty() && need.want.stat != "ww3") {
                const auto& g = found->second;
                storm = GfsChart::gridSector(sectorId, g);
                break;
            }
        }
        if (storm.id.empty() && !grids.empty()) {   // only the wave file: its own grid
            const auto& g = grids.begin()->second;
            storm = GfsChart::gridSector(sectorId, g);
        }
    }
    if (areaView) {   // the extent of the data of the first field, a little outside
        for (const auto& need : GfsChart::needs(*product, hour)) {
            const auto found = grids.find(need.want.key);
            if (found != grids.end() && !found->second.empty()) {
                auto extent = GfsChart::gridSector("AREA", found->second);
                const double padLon = (extent.east - extent.west) * 0.04, padLat = (extent.north - extent.south) * 0.04;
                area = GfsChart::Sector{"AREA", std::max(area.west, extent.west - padLon), std::max(area.south, extent.south - padLat), std::min(area.east, extent.east + padLon), std::min(area.north, extent.north + padLat)};
                break;
            }
        }
    }
    stage("other runs");   // (a field missing from the run read from its pieces or an earlier run)
    if (!product->extras.empty()) {
        addExtras(session, *product, run, hour, grids);
    }
    stage("extras");
    for (const auto& key : variant.hideKeys) {   // the layers the person took out
        if (std::any_of(product->layers.begin(), product->layers.end(), [&key] (const auto& layer) { return layer.first == key; })) {
            grids.erase(key);
        }
    }
    if (!variant.overlayModels.empty() && variant.kind == Variant::Kind::None && !isHafs(model)) {   // the other models' lines over this one's
        if (!addOverlays(session, composed, grids, model, run, hour, variant.overlayModels, variant.overlayKeepFill, error)) {
            return {};
        }
    }
    if (!variant.crossModel.empty() && !variant.crossChart.empty() && variant.kind == Variant::Kind::None && !isHafs(model)) {   // another model's fill over this one's (a time it lacks is said in the title)
        addCrossFill(session, composed, grids, run, hour, model, variant.crossModel, variant.crossChart);
    }
    for (const auto& id : overlays) {   // "post:<model>:<chart id>": one of the SPC's chances as lines (the picker's "SPC chances")
        if (id.compare(0, 5, "post:") == 0 && variant.kind == Variant::Kind::None && !isHafs(model)) {
            const auto colon = id.find(':', 5);
            if (colon != std::string::npos) {
                addCrossFill(session, composed, grids, run, hour, model, id.substr(5, colon - 5), id.substr(colon + 1) + "@lines");
            }
        }
    }
    stage("overlays read");
    const auto prefs = OptionPrefs::read();
    GfsChart::Probe bareProbe;   // (a bare chart needs the place of its map to cut it out)
    auto options = chartOptions(prefs, sectorId, localLat, localLon, localName, variant, probe, &bareProbe);
    options.outlineArea = prefs.outlineArea && GfsChart::regionalModel(model);
    static const GfsClimate climate{UtilityGrib::gdalBinDir()};
    options.climate = &climate;
    options.palettes = PaletteStore::all();   // the user's own scales (the Colors editor)
    if (!variant.bare) {
        options.lines = Coast::borders();
        {   // the cities, biggest first: where a chart's point numbers go (the median / 10th / 90th temperature chart)
            static const auto places = [] {
                CitiesExtended::create();
                auto cities = CitiesExtended::cities;
                std::stable_sort(cities.begin(), cities.end(), [] (const CityExt& a, const CityExt& b) { return a.population > b.population; });
                std::vector<std::pair<float, float>> out;
                for (const auto& city : cities) {
                    out.emplace_back(static_cast<float>(city.longitude), static_cast<float>(city.latitude));
                }
                return out;
            }();
            options.places = places;
        }
    }
    if (isHafs(model)) {   // the model's own track and wind radii for the storm, drawn on the chart
        const auto text = URL::getBytes(gfs.fileUrl(run, 0, "trak"));
        options.track = GfsChart::parseTrack(text.toStdString());
        options.trackName = model == "HAFSB" ? "HAFS-B" : "HAFS-A";
        const std::string other = model == "HAFSB" ? "HAFSA" : "HAFSB";   // the other version, for comparing
        const auto otherText = URL::getBytes(data(session.folder(), other, stormId).fileUrl(run, 0, "trak"));
        options.trackOther = GfsChart::parseTrack(otherText.toStdString());
        options.trackOtherName = other == "HAFSB" ? "HAFS-B" : "HAFS-A";
        if (product->id.compare(0, 5, "swath") == 0) {   // the swaths are of the whole parent domain: only the storm's part is shown
            storm = GfsChart::cropToTrack(storm, options.track, hour, 4.0);
        }
    }
    stage("options");
    if (variant.kind != Variant::Kind::None && !isHafs(model) && !applyVariant(session, gfs, model, product, grids, run, hour, variant, climate, options, error)) {
        return {};
    }
    stage("after read");
    const auto image = GfsChart::render(*product, *sector, grids, run, hour, options);
    stageAt = std::chrono::steady_clock::now();   // (render() timed its own stages)
    if (image.isNull()) {
        error = product->derive ? "the chart could not be drawn (some charts need a connection the first time, for the climatology, or the record is not in this run at this hour)" : "the " + model + " chart could not be drawn";
        return {};
    }
    QByteArray bytes;
    QBuffer buffer{&bytes};
    buffer.open(QIODevice::WriteOnly);
    if (variant.bare && options.probe != nullptr && options.probe->valid()) {   // the map part alone, with the ground clear
        auto * p = options.probe;
        QImage cut = image.copy(QRect{static_cast<int>(p->areaLeft), static_cast<int>(p->areaTop), static_cast<int>(p->areaWidth), static_cast<int>(p->areaHeight)}).convertToFormat(QImage::Format_ARGB32_Premultiplied);
        const QRgb ground = qPremultiply(qRgb(244, 244, 244));
        for (int y = 0; y < cut.height(); y++) {
            auto * row = reinterpret_cast<QRgb *>(cut.scanLine(y));
            for (int x = 0; x < cut.width(); x++) {
                if (row[x] == ground) {
                    row[x] = 0;
                }
            }
        }
        // the chart's frame and its soft edge are on the first pixels of the map: they take the colour of the pixel inside them (else a line shows where the copies of a whole-world chart meet, at the date line)
        constexpr int rim = 3;
        if (cut.width() > 4 * rim && cut.height() > 4 * rim) {
            for (int y = 0; y < cut.height(); y++) {
                auto * row = reinterpret_cast<QRgb *>(cut.scanLine(y));
                for (int i = 0; i < rim; i++) {
                    row[i] = row[rim];
                    row[cut.width() - 1 - i] = row[cut.width() - 1 - rim];
                }
            }
            for (int i = 0; i < rim; i++) {
                std::memcpy(cut.scanLine(i), cut.scanLine(rim), static_cast<size_t>(cut.bytesPerLine()));
                std::memcpy(cut.scanLine(cut.height() - 1 - i), cut.scanLine(cut.height() - 1 - rim), static_cast<size_t>(cut.bytesPerLine()));
            }
        }
        p->areaLeft = 0.0;
        p->areaTop = 0.0;
        p->areaWidth = cut.width();
        p->areaHeight = cut.height();
        p->imageWidth = cut.width();
        p->imageHeight = cut.height();
        if (variant.imageReady) {
            variant.imageReady(cut);
            if (variant.imageOnly) {
                return QByteArray{"drawn"};
            }
        }
        stage("cut");
        cut.save(&buffer, "PNG", framePngQuality);
        stage("png");
        return bytes;
    }
    if (variant.imageReady) {
        variant.imageReady(image);
        if (variant.imageOnly) {
            return QByteArray{"drawn"};
        }
    }
    image.save(&buffer, "PNG", framePngQuality);
    stage("png");
    return bytes;
    } catch (const std::exception& problem) {   // (a chart's own code that looks up a grid the data did not have: said, not the end of the program)
        error = problem.what();
        if (dynamic_cast<const std::out_of_range *>(&problem) != nullptr) {
            error = "the chart is missing some of its data (" + error + ")";
        }
        return {};
    }
}

std::vector<std::string> GfsRender::hafsStorms(const std::string& model, std::string& cycle) {
    std::vector<std::string> storms;
    if (!isHafs(model)) {
        return storms;
    }
    const std::string letter = model == "HAFSB" ? "b" : "a";
    auto t = QDateTime::currentDateTimeUtc();
    t = QDateTime{t.date(), QTime{t.time().hour() / 6 * 6, 0}, QTimeZone::utc()};
    for (int back = 0; back < 6 && storms.empty(); back++, t = t.addSecs(-6 * 3600)) {   // the newest cycle that has any
        const auto folder = Servers::first("nomads", "https://nomads.ncep.noaa.gov/pub/data/nccf/com") + "/hafs/prod/hfs" + letter + "." + t.toString("yyyyMMdd").toStdString() + "/" + t.toString("HH").toStdString() + "/";
        const auto text = QString::fromUtf8(URL::getBytes(folder));
        std::set<std::string> found;
        const QRegularExpression pattern{"href=\"([0-9]{2}[lecwsa])\\." + QString::fromStdString(t.toString("yyyyMMddHH").toStdString()) + "\\.hfs" + QString::fromStdString(letter) + "\\.storm\\.atm\\.f126\\.grb2\""};
        for (auto it = pattern.globalMatch(text); it.hasNext();) {
            found.insert(it.next().captured(1).toStdString());
        }
        storms.assign(found.begin(), found.end());
        cycle = t.toString("HH").toStdString() + "Z";
    }
    return storms;
}

std::vector<GfsChart::TrackPoint> GfsRender::hafsTrack(const std::string& model, const std::string& storm, std::string& cycle) {
    const auto gfs = data({}, model, storm);
    GfsData::Run run;
    if (!isHafs(model) || !newestRun(gfs, run, storm)) {
        return {};
    }
    cycle = run.cycle + "Z";
    return GfsChart::parseTrack(URL::getBytes(gfs.fileUrl(run, 0, "trak")).toStdString());
}

bool GfsRender::phaseTrack(Session& session, const std::string& model, const std::string& runId, const std::string& validTime, double lat, double lon, int hoursAhead,
                           std::vector<PhaseSpace::Point>& out, std::string& error, const std::function<void(const PhaseSpace::Point&)>& progress, const std::string& storm) {
    const auto * def = GfsModels::find(model);
    if (def == nullptr || runId.size() < 10 || validTime.size() < 10) {
        error = "no run";
        return false;
    }
    const auto gfs0 = data(session.folder(), model, storm);
    const GfsData::Run run{runId.substr(0, 8), runId.substr(8, 2)};
    auto runTime = QDateTime::fromString(QString::fromStdString(runId.substr(0, 10)), "yyyyMMddHH");
    auto fixTime = QDateTime::fromString(QString::fromStdString(validTime.substr(0, 10)), "yyyyMMddHH");
    runTime.setTimeZone(QTimeZone::utc());
    fixTime.setTimeZone(QTimeZone::utc());
    const int first = std::max(0, static_cast<int>(runTime.secsTo(fixTime) / 3600));
    std::vector<int> hours;
    for (const auto& h : def->hours) {
        for (int hour = h.from; hour <= h.to; hour += std::max(1, h.step)) {
            if (hour >= first && hour % 6 == 0 && hour <= first + hoursAhead + 5 && (hours.empty() || hour > hours.back())) {
                hours.push_back(hour);
            }
        }
    }
    if (hours.empty()) {
        error = "the run has no forecast hours from that time";
        return false;
    }
    static const int levels[] = {900, 850, 800, 700, 600, 500, 400, 300};
    double clat = lat, clon = lon;
    int missed = 0;
    std::vector<PhaseSpace::Point> raw;
    std::vector<PhaseSpace::Levels> grids;   // (kept until the heading of each is known: the next point's)
    for (const int hour : hours) {
        auto gfs = gfs0;
        GfsData::Box box;
        box.west = std::max(-180.0, std::floor(clon) - 7.0);
        box.east = std::min(180.0, std::floor(clon) + 8.0);
        box.south = std::max(-90.0, std::floor(clat) - 7.0);
        box.north = std::min(90.0, std::floor(clat) + 8.0);
        gfs.setBox(box);
        std::vector<GfsData::Need> needs;
        const auto want = [&] (const std::string& key, const std::string& variable, const std::string& level) {
            GfsData::Want w;
            w.key = key;
            w.variable = variable;
            w.level = level;
            needs.push_back({hour, w});
        };
        want("P", "PRMSL", "mean sea level");
        for (const int level : levels) {
            want("H" + std::to_string(level), "HGT", std::to_string(level) + " mb");
        }
        for (const int level : {850, 700}) {   // the winds, for the vorticity that finds the centre of a storm with no closed low at the surface
            want("U" + std::to_string(level), "UGRD", std::to_string(level) + " mb");
            want("V" + std::to_string(level), "VGRD", std::to_string(level) + " mb");
        }
        std::map<std::string, GfsGrid::Grid> got;
        std::string message;
        for (int attempt = 0; attempt < 3; attempt++) {
            std::vector<GfsData::Need> still;
            for (const auto& need : needs) {
                if (got.count(need.want.key) == 0) {
                    still.push_back(need);
                }
            }
            if (still.empty()) {
                break;
            }
            std::map<std::string, GfsGrid::Grid> more;
            gfs.load(run, still, more, message);
            got.insert(more.begin(), more.end());
            if (more.empty() && attempt > 0) {
                break;
            }
        }
        const auto pressure = got.find("P");
        PhaseSpace::Point point;
        point.hour = hour;
        point.lat = clat;
        point.lon = clon;
        if (pressure == got.end()) {
            error = message.empty() ? "the model has no sea level pressure for hour " + std::to_string(hour) : message;
            if (++missed >= 2 || raw.empty()) {
                break;
            }
            continue;
        }
        const auto smooth = GfsGrid::smoothed(pressure->second, 2);
        // the centre: the lowest pressure near where the storm was, unless a stronger spin (850 / 700 mb vorticity) lies elsewhere in reach and the pressure has no real low there: a wave or an invest
        // has a trough, not a closed low, and its lowest pressure sits on the nearest ridge's edge or the daily tide
        double foundLat = clat, foundLon = clon, value = 0.0;
        const double search = raw.empty() ? 2.5 : 4.0;   // degrees: the first look is round the fix, then as far as a storm moves in six hours
        const bool lowFound = PhaseSpace::lowestNear(smooth, clat, clon, search, foundLat, foundLon, value);
        double spinLat = clat, spinLon = clon, spin = 0.0;
        bool haveSpin = false;
        if (got.count("U850") && got.count("V850") && got.count("U700") && got.count("V700")) {
            auto vorticity = GfsGrid::scaled(GfsGrid::vorticity(got["U850"], got["V850"]), 0.5);
            const auto upper = GfsGrid::vorticity(got["U700"], got["V700"]);
            if (vorticity.values.size() == upper.values.size()) {
                for (size_t i = 0; i < vorticity.values.size(); i++) {
                    vorticity.values[i] += 0.5f * upper.values[i];
                }
                auto smoothVorticity = GfsGrid::smoothed(vorticity, 4);
                if (clat < 0.0) {   // the southern hemisphere spins the other way
                    smoothVorticity = GfsGrid::scaled(smoothVorticity, -1.0);
                }
                const double step = std::max(0.1, smoothVorticity.step);
                double best = 0.0;
                for (double la = clat - search; la <= clat + search; la += step) {
                    for (double lo = clon - search; lo <= clon + search; lo += step) {
                        const double v = smoothVorticity.sample(lo > 180.0 ? lo - 360.0 : lo < -180.0 ? lo + 360.0 : lo, la);
                        const double score = std::isnan(v) ? 0.0 : v - 5e-6 * std::hypot(la - clat, lo - clon);   // (a mild pull toward where it was)
                        if (score > best) {
                            best = score;
                            spin = v;
                            spinLat = la;
                            spinLon = lo;
                            haveSpin = true;
                        }
                    }
                }
            }
        }
        if (haveSpin && spin > 3e-5) {   // a real spin
            // the pressure's low, if there is one within 1.5 degrees of the spin: the centre of a storm that has a surface low is that low
            double nearLat = spinLat, nearLon = spinLon, nearValue = 0.0;
            if (PhaseSpace::lowestNear(smooth, spinLat, spinLon, 1.5, nearLat, nearLon, nearValue)) {
                foundLat = nearLat;
                foundLon = nearLon;
                value = nearValue;
            } else {
                foundLat = spinLat;
                foundLon = spinLon;
            }
            clat = foundLat;
            clon = foundLon;
            point.lat = clat;
            point.lon = clon;
            point.pressure = value > 2000.0 ? value / 100.0 : value;
        } else if (lowFound) {
            clat = foundLat;
            clon = foundLon;
            point.lat = clat;
            point.lon = clon;
            point.pressure = value > 2000.0 ? value / 100.0 : value;
        }
        PhaseSpace::Levels heights;
        for (const int level : levels) {
            const auto found = got.find("H" + std::to_string(level));
            if (found != got.end()) {
                heights[level] = found->second;
            }
        }
        raw.push_back(point);
        grids.push_back(std::move(heights));
    }
    if (raw.empty()) {
        if (error.empty()) {
            error = "nothing could be read";
        }
        return false;
    }
    // the heading of each point from its neighbours, then the phase space
    out.clear();
    for (size_t i = 0; i < raw.size(); i++) {
        const size_t a = i > 0 ? i - 1 : i, b = i + 1 < raw.size() ? i + 1 : i;
        double heading = -1.0;
        if (a != b && PhaseSpace::kilometres(raw[a].lat, raw[a].lon, raw[b].lat, raw[b].lon) > 30.0) {
            heading = PhaseSpace::bearing(raw[a].lat, raw[a].lon, raw[b].lat, raw[b].lon);
        }
        auto point = PhaseSpace::measure(grids[i], raw[i].lat, raw[i].lon, heading);
        point.hour = raw[i].hour;
        point.valid = static_cast<long>(runTime.toSecsSinceEpoch()) + raw[i].hour * 3600L;
        point.pressure = raw[i].pressure;
        out.push_back(point);
        if (progress) {
            progress(point);
        }
    }
    const bool any = std::any_of(out.begin(), out.end(), [] (const PhaseSpace::Point& p) { return p.ok; });
    if (!any) {
        error = "too few pressure levels of " + model + " could be read to measure the heights' range";
    }
    return any;
}

QByteArray GfsRender::sideBySide(Session& session, const std::vector<Panel>& panels, const std::string& sector, const std::string& validTime, int columns, double scale, std::string& error) {
    std::vector<QImage> images;
    std::string problems;
    for (const auto& panel : panels) {
        Variant variant;
        variant.validTime = validTime;
        variant.member = panel.member;
        variant.scale = scale;
        std::string why;
        const auto bytes = png(session, panel.model, panel.param, sector, "", 0, {}, why, nullptr, variant);
        QImage image;
        if (bytes.isEmpty() || !image.loadFromData(bytes)) {
            problems += (problems.empty() ? "" : "; ") + panel.model + " " + panel.param + (panel.member.empty() ? "" : " " + panel.member) + ": " + (why.empty() ? "no picture" : why);
        }
        images.push_back(image);
    }
    int cellWidth = 0, cellHeight = 0, drawn = 0;
    for (const auto& image : images) {
        if (!image.isNull()) {
            cellWidth = std::max(cellWidth, image.width());
            cellHeight = std::max(cellHeight, image.height());
            drawn++;
        }
    }
    error = problems;
    if (drawn == 0) {
        return {};
    }
    columns = std::max(1, std::min(columns, static_cast<int>(images.size())));
    const int rows = (static_cast<int>(images.size()) + columns - 1) / columns;
    QImage sheet(cellWidth * columns, cellHeight * rows, QImage::Format_ARGB32);
    sheet.fill(Qt::white);
    QPainter painter{&sheet};
    for (size_t i = 0; i < images.size(); i++) {
        if (!images[i].isNull()) {
            painter.drawImage(static_cast<int>(i % static_cast<size_t>(columns)) * cellWidth, static_cast<int>(i / static_cast<size_t>(columns)) * cellHeight, images[i]);
        }
    }
    painter.end();
    QByteArray out;
    QBuffer buffer{&out};
    buffer.open(QIODevice::WriteOnly);
    sheet.save(&buffer, "PNG");
    return out;
}
