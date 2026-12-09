// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#ifdef WXQT_MAPLIBRE

#include "mapkit/OfflineMapDownload.h"
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QCoreApplication>
#include <thread>
#include "objects/NetManager.h"
#include <QRegularExpression>
#include <QSysInfo>
#include <QTimeZone>

namespace {
    const char * const toolBase = "https://github.com/protomaps/go-pmtiles/releases/download/v1.31.2/";
    // the checksums GitHub publishes for the release's files
#if defined(Q_OS_WIN)
    const char * const toolFile = "go-pmtiles_1.31.2_Windows_x86_64.zip";
    const char * const toolSum = "a658baa4d7e55020aef6ca17bd9ff9faa1582671266b36f58c52db0ac8e785a1";
    const char * const toolName = "pmtiles.exe";
#else
    const bool arm = QSysInfo::currentCpuArchitecture() == "arm64";
    const char * const toolFile = arm ? "go-pmtiles_1.31.2_Linux_arm64.tar.gz" : "go-pmtiles_1.31.2_Linux_x86_64.tar.gz";
    const char * const toolSum = arm ? "f8bd47e7ea866863489cad588fbaf2f31f42e5821f7a03f009b3769f05801cb1" : "3ed7dbf4ec2e6dfe5e25b6f70d1ffc932729f93c86db353bf514dd71010a312f";
    const char * const toolName = "pmtiles";
#endif
    const char * const builds = "https://build.protomaps.com/";
    const char * const letters = "https://raw.githubusercontent.com/protomaps/basemaps-assets/028c18f713baecad011301ff7a69acc39bcc2ae7/fonts/";

    struct Letters {
        const char * face;
        const char * range;
    };
    // Latin letters, their accents and the punctuation: what the names of this area are written in
    const Letters needed[] = {
        {"Noto Sans Regular", "0-255"}, {"Noto Sans Regular", "256-511"}, {"Noto Sans Regular", "512-767"}, {"Noto Sans Regular", "768-1023"},
        {"Noto Sans Regular", "7680-7935"}, {"Noto Sans Regular", "8192-8447"}, {"Noto Sans Italic", "0-255"}, {"Noto Sans Italic", "256-511"},
        {"Noto Sans Italic", "512-767"}, {"Noto Sans Italic", "768-1023"}, {"Noto Sans Italic", "7680-7935"}, {"Noto Sans Italic", "8192-8447"}};
}

OfflineMapDownload::OfflineMapDownload(const QString& folder, const QString& bbox, int maxZoom, std::function<void(const QString&)> report, std::function<void(const QString&)> done)
    : folder{folder}, bbox{bbox}, maxZoom{maxZoom}, report{std::move(report)}, done{std::move(done)} {}

OfflineMapDownload::~OfflineMapDownload() {
    cancel();
}

bool OfflineMapDownload::possible(QString * why) {
    const auto cpu = QSysInfo::currentCpuArchitecture();
#if defined(Q_OS_WIN)
    const bool yes = cpu == "x86_64";
#elif defined(Q_OS_LINUX)
    const bool yes = cpu == "x86_64" || cpu == "arm64";
#else
    const bool yes = false;
#endif
    if (!yes && why != nullptr) {
        *why = "the download is set up for Windows and Linux on 64-bit computers only";
    }
    return yes;
}

QString OfflineMapDownload::tool() const {
    return work() + "/" + toolName;
}

void OfflineMapDownload::start() {
    if (QString why; !possible(&why)) {
        finish(why);
        return;
    }
    QDir{work()}.removeRecursively();   // (what a program that was closed in the middle left)
    if (!QDir{}.mkpath(work())) {
        finish("the folder cannot be made: " + folder);
        return;
    }
    getTool();
}

// Every download goes through the program's network client (objects/NetManager), so the Network window lists it and can stop it. A request blocks, so it is made on a thread of its own and the
// answer comes back on the interface thread (unless this object is gone or finished by then)
void OfflineMapDownload::get(const QString& url, const QString& what, std::function<void(const QByteArray&)> then, const QByteArray& range) {
    const auto flag = alive;
    std::thread([self = this, flag, url = url.toStdString(), what, then, range] {
        NetManager::Scope scope{NetManager::Priority::Background};
        const auto result = NetManager::get(url, range);
        QMetaObject::invokeMethod(qApp, [self, flag, what, then, result] {
            if (!*flag || self->over) {
                return;
            }
            if (result.status / 100 != 2) {
                self->finish(what + " could not be downloaded (" + (result.status == 0 ? QString{"no answer"} : "HTTP status " + QString::number(result.status)) + ")");
                return;
            }
            then(result.bytes);
        }, Qt::QueuedConnection);
    }).detach();
}

void OfflineMapDownload::run(const QString& program, const QStringList& arguments, const QString& what, std::function<void()> then, const QString& transferUrl) {
    if (process) {
        process.release()->deleteLater();   // (this can be called from that process's own signal)
    }
    process = std::make_unique<QProcess>();
    auto * p = process.get();
    transfer.reset();
    if (!transferUrl.isEmpty()) {   // the tool reads the map from the server by itself: its progress is a row of the Network window, which can stop it
        const auto flag = alive;
        transfer = std::make_unique<NetManager::Transfer>(transferUrl.toStdString(), "cut out by go-pmtiles: " + bbox.toStdString() + ", zoom 0-" + std::to_string(maxZoom), [this, flag] {
            QMetaObject::invokeMethod(qApp, [this, flag] {
                if (*flag && !over) {
                    finish("stopped in the Network window");
                }
            }, Qt::QueuedConnection);
        });
    }
    p->setWorkingDirectory(work());
    p->setProcessChannelMode(QProcess::MergedChannels);
    auto said = std::make_shared<QByteArray>();
    QObject::connect(p, &QProcess::readyRead, p, [this, p, what, said] {
        const auto more = p->readAll();
        *said = (*said + more).right(2000);
        static const QRegularExpression percent{"(\\d{1,3})%"};
        auto it = percent.globalMatch(QString::fromUtf8(more));
        QString last;
        while (it.hasNext()) {
            last = it.next().captured(1);
        }
        if (!last.isEmpty() && !over) {
            report(what + "  " + last + "%");
        }
        if (transfer) {   // the tool's bar reads "( 6.6 kB/3.3 MB, 39 kB/s)": the bytes so far and in all
            static const QRegularExpression bytes{R"(\(\s*([\d.]+)\s*([kMGT]?)B\s*/\s*([\d.]+)\s*([kMGT]?)B)"};
            const auto unit = [] (const QString& u) { return u == "k" ? 1e3 : u == "M" ? 1e6 : u == "G" ? 1e9 : u == "T" ? 1e12 : 1.0; };
            auto found = bytes.globalMatch(QString::fromUtf8(more));
            QRegularExpressionMatch lastMatch;
            while (found.hasNext()) {
                lastMatch = found.next();
            }
            if (lastMatch.hasMatch()) {
                transfer->progress(static_cast<long long>(lastMatch.captured(1).toDouble() * unit(lastMatch.captured(2))), static_cast<long long>(lastMatch.captured(3).toDouble() * unit(lastMatch.captured(4))));
            }
        }
    });
    QObject::connect(p, &QProcess::finished, p, [this, what, said, then] (int code, QProcess::ExitStatus status) {
        if (over) {
            return;
        }
        if (code != 0 || status != QProcess::NormalExit) {
            finish(what + " failed: " + QString::fromUtf8(*said).trimmed().section('\n', -1).right(200));
            return;
        }
        then();
    });
    QObject::connect(p, &QProcess::errorOccurred, p, [this, what] (QProcess::ProcessError error) {
        if (!over && error == QProcess::FailedToStart) {
            finish(what + " could not be started");
        }
    });
    report(what + "...");
    p->start(program, arguments);
}

void OfflineMapDownload::getTool() {
    report("getting the extraction tool...");
    get(QString{toolBase} + toolFile, "the extraction tool", [this] (const QByteArray& data) {
        if (QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex() != QByteArray{toolSum}) {
            finish("the extraction tool is not the file expected (its checksum differs): nothing was run");
            return;
        }
        QFile file{work() + "/" + toolFile};
        if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size()) {
            finish("the extraction tool could not be saved");
            return;
        }
        file.close();
        run("tar", {"-xf", toolFile, toolName}, "unpacking the tool", [this] {   // (Windows' own tar reads a zip)
            QFile::setPermissions(tool(), QFile::permissions(tool()) | QFileDevice::ExeOwner);
            findBuild(QDateTime::currentDateTimeUtc().date(), 8);
        });
    });
}

// the newest daily build that is there: today's, else back a day at a time
void OfflineMapDownload::findBuild(const QDate& day, int left) {
    if (left == 0) {
        finish("no recent map build was found at " + QString{builds});
        return;
    }
    report("looking for the newest map...");
    const auto url = builds + day.toString("yyyyMMdd") + ".pmtiles";
    const auto flag = alive;
    std::thread([self = this, flag, url = url.toStdString(), day, left] {   // (a read of the first byte: there, or not)
        NetManager::Scope scope{NetManager::Priority::Background};
        const auto result = NetManager::get(url, "bytes=0-0");
        QMetaObject::invokeMethod(qApp, [self, flag, url, day, left, ok = result.status / 100 == 2] {
            if (!*flag || self->over) {
                return;
            }
            if (!ok) {
                self->findBuild(day.addDays(-1), left - 1);
                return;
            }
            self->build = QString::fromStdString(url);
            self->getLetters(0);
        }, Qt::QueuedConnection);
    }).detach();
}

void OfflineMapDownload::getLetters(int at) {
    if (at >= static_cast<int>(std::size(needed))) {
        if (!fillLetters()) {
            finish("the label letters could not be saved");
            return;
        }
        extract();
        return;
    }
    const QString face = needed[at].face, name = QString{needed[at].range} + ".pbf";
    report(QString{"getting the label letters  %1 of %2"}.arg(at + 1).arg(std::size(needed)));
    get(letters + QString{face}.replace(' ', "%20") + "/" + name, "the label letters", [this, at, face, name] (const QByteArray& data) {
        const auto dir = work() + "/fonts/" + face;
        QDir{}.mkpath(dir);
        QFile file{dir + "/" + name};
        if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size()) {
            finish("the label letters could not be saved");
            return;
        }
        getLetters(at + 1);
    });
}

// Every other range of each face as an empty file, which draws nothing. A range that is asked for and is not there (the syllabics of northern Canada's names,
// at a view of the whole country) makes MapLibre give back a black picture without saying that anything failed
bool OfflineMapDownload::fillLetters() const {
    for (const auto * face : {"Noto Sans Regular", "Noto Sans Italic"}) {
        for (int first = 0; first < 65536; first += 256) {
            QFile file{work() + "/fonts/" + face + "/" + QString::number(first) + "-" + QString::number(first + 255) + ".pbf"};
            if (!file.exists() && !file.open(QIODevice::WriteOnly)) {
                return false;
            }
        }
    }
    return true;
}

void OfflineMapDownload::extract() {
    run(tool(), {"extract", build, work() + "/basemap.pmtiles", "--bbox=" + bbox, "--maxzoom=" + QString::number(maxZoom)}, "downloading the map", [this] { verify(); }, build);
}

void OfflineMapDownload::verify() {
    run(tool(), {"verify", work() + "/basemap.pmtiles"}, "checking the map", [this] { install(); });
}

void OfflineMapDownload::install() {
    if (beforeInstall) {
        beforeInstall();
    }
    // the letters first: a map without them draws without names, the other way round is no map
    QDir{folder + "/fonts"}.removeRecursively();
    if (!QDir{}.rename(work() + "/fonts", folder + "/fonts")) {
        finish("the label letters could not be put in place");
        return;
    }
    const auto target = folder + "/basemap.pmtiles";
    const auto old = work() + "/old.pmtiles";   // (kept until the new one is there; removed with the folder)
    QFile::rename(target, old);
    if (!QFile::rename(work() + "/basemap.pmtiles", target)) {
        QFile::rename(old, target);
        finish("the map could not be put in place");
        return;
    }
    finish({});
}

void OfflineMapDownload::finish(const QString& problem) {
    if (over) {
        return;
    }
    over = true;
    *alive = false;
    transfer.reset();
    if (process && process->state() != QProcess::NotRunning) {   // (stopped from the Network window: the tool is still going)
        process->kill();
        process->waitForFinished(3000);
    }
    QDir{work()}.removeRecursively();
    const auto tell = done;   // (it may delete this)
    tell(problem);
}

void OfflineMapDownload::cancel() {
    if (over) {
        return;
    }
    over = true;
    *alive = false;
    transfer.reset();
    if (process && process->state() != QProcess::NotRunning) {
        process->kill();
        process->waitForFinished(3000);
    }
    process.reset();
    QDir{work()}.removeRecursively();
}

#endif  // WXQT_MAPLIBRE
