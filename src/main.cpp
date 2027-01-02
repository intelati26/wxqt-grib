// *****************************************************************************
// * Copyright (c) 2020, 2021, 2022, 2023, 2024 joshua.tee@gmail.com. All rights reserved.
// *
// * Refer to the COPYING file of the official project for license.
// *****************************************************************************

#include <future>
#include <QApplication>
#include <QHelpEvent>
#include <QToolTip>
#include <QCursor>
#include <QElapsedTimer>
#include <QFile>
#include <QKeyEvent>
#include <QWheelEvent>
#include "outages/OutageDashboard.h"
#include "settings/PlaceSearch.h"
#include "cfs/CfsArchiveIndex.h"
#include "cfs/CfsPlumeViewer.h"
#include "cfs/EnsemblePercentileViewer.h"
#include "cfs/ModelBiasViewer.h"
#include "cfs/ModelCompareViewer.h"
#include "cfs/UtilityCfs.h"
#include "gfs/GfsClimate.h"
#include "hurricane/ReconViewer.h"
#include "radar/MapWidget.h"
#include "drought/DroughtCrops.h"
#include "util/PermanentCache.h"
#include "drought/DroughtViewer.h"
#include "gfs/GribScanIndex.h"
#include "hurricane/SarWindsViewer.h"
#include "hurricane/AtcfFeedViewer.h"
#include "hurricane/AscatUhrViewer.h"
#include "space/SatelliteOrbit.h"
#include "space/SatellitePassViewer.h"
#include "space/SatellitePasses.h"
#include "vis/GoesViewer.h"
#include "vis/UtilityGoes.h"
#include "util/HomeThumbnails.h"
#include "objects/NetManager.h"
#include "objects/URL.h"
#include "ui/NetStatus.h"
#include "ui/ZoomImage.h"
#include <QMainWindow>
#include <exception>
#include <QMetaObject>
#include <QDebug>
#include <QPixmap>
#include <QTabWidget>
#include <QThreadPool>
#include <QComboBox>
#include <QListWidget>
#include <QPushButton>
#include <QDialog>
#include <QTimer>
#include <QRegularExpression>
#include "models/MrmsVerifyViewer.h"
#include "misc/ForecastPointExtended.h"
#include "misc/NwsNoticesViewer.h"
#include <QThread>
#include "common/GlobalVariables.h"
#include "gfs/GfsModels.h"
#include "gfs/Servers.h"
#include "misc/HelpViewer.h"
#include <atomic>
#include <thread>
#include <QJsonDocument>
#include <QJsonArray>
#include "gfs/CatalogCheck.h"
#include "gfs/ServerStatus.h"
#include "settings/SettingsCatalogueBox.h"
#include "settings/SettingsSourcesBox.h"
#include <QDir>
#include <QStandardPaths>
#include "gfs/GfsRender.h"
#include "gfs/ChartBench.h"
#include "gfs/Hdf5Range.h"
#include "tropical/PhaseViewer.h"
#include "misc/AhdViewer.h"
#include "misc/FeedViewer.h"
#include "rivers/RiverForecastList.h"
#include "misc/ProductViewer.h"
#include "misc/SevereDashboard.h"
#include "misc/OutlookNav.h"
#include "spc/AbpgExtended.h"
#include "spc/SpcCompMap.h"
#include "spc/SpcFireSummary.h"
#include "spc/SpcFireWeatherOutlook.h"
#include "spc/SpcMeso.h"
#include "spc/SpcStormReports.h"
#include "spc/SpcSwoDay1.h"
#include "spc/SpcSwoSummary.h"
#include "spc/SpcTstormOutlooks.h"
#include "spc/SvrComparison.h"
#include "spc/WatchProbabilityViewer.h"
#include "space/UtilitySun.h"
#include "space/SolarFleetViewer.h"
#include "space/SunViewer.h"
#include "models/AnalysisLoop.h"
#include "models/BufkitRunsViewer.h"
#include "models/SubhourlyViewer.h"
#include "gfs/Cfs30Loader.h"
#include "gfs/WpcPppLoader.h"
#include "gfs/Ec46Loader.h"
#include "gfs/MrmsLoader.h"
#include "spcrefs/SpcRefsLoader.h"
#include "hurricane/HafsIntensity.h"
#include "hurricane/AceForecastViewer.h"
#include <QBuffer>
#include <QTimeZone>
#include "ui/ChartExport.h"
#include "ui/ExportDialog.h"
#include "sounding/SoundingHazard.h"
#include "models/UtilityModelNcepInterface.h"
#include "gfs/GfsChart.h"
#include "misc/NiceWeatherCache.h"
#include "misc/NiceWeatherOutlook.h"
#include "hurricane/HurricaneViewer.h"
#include "mapkit/MasterMapViewer.h"
#include "mapkit/VortexSection.h"
#include "climate/TempHistoryViewer.h"
#include "mapkit/WorldRender.h"
#include "mapkit/ModelChartLayer.h"
#include "misc/NbmText.h"
#include "mapkit/UpperAirLayer.h"
#include "dashboard/Dashboards.h"
#include "models/CamsViewer.h"
#include "settings/SettingsMain.h"
#include "mrms/MrmsSectionViewer.h"
#include "models/ModelScreen.h"
#include "models/ChartPickers.h"
#include "tropical/CiraStorm.h"
#include "models/ModelViewer.h"
#include "history/EventsViewer.h"
#include "history/HistoryCursor.h"
#include "settings/CacheSummaryViewer.h"
#include "ui/NetStatus.h"
#include "models/SoundingViewer.h"
#include "util/Utility.h"
#include "hurricane/ReconViewer.h"
#include "hurricane/SeasonViewer.h"
#include "spc/SpcSwoStateGraphics.h"
#include "tornado/TornadoYearsViewer.h"
#include "ui/MainWindow.h"
#include "views/StarterViewer.h"
#include "ui/ToolbarGroups.h"
#include "util/AppState.h"
#include "util/ContactPrompt.h"
#include "util/CrashLog.h"
#include "util/MyApplication.h"
#include "util/UtilityTheme.h"

namespace {
    // an exception thrown inside an event handler would otherwise unwind through Qt and end the program: log it, keep running
    class WxqtApplication : public QApplication {
    public:
        using QApplication::QApplication;
        bool notify(QObject * receiver, QEvent * event) override {
            try {
                const bool handled = QApplication::notify(receiver, event);
                // a long plain tooltip would run across the whole screen (Qt does not wrap plain text): show it again as a box 440 pixels wide
                if (event->type() == QEvent::ToolTip && QToolTip::isVisible()) {
                    const auto text = QToolTip::text();
                    if (text.size() > 100 && !Qt::mightBeRichText(text)) {
                        QToolTip::showText(static_cast<QHelpEvent *>(event)->globalPos(), "<table width=\"440\"><tr><td>" + text.toHtmlEscaped().replace("\n", "<br>") + "</td></tr></table>", qobject_cast<QWidget *>(receiver));
                    }
                }
                return handled;
            } catch (const std::exception& e) {
                CrashLog::write(std::string{"exception in an event handler (ignored): "} + e.what() + " [" +
                                (receiver != nullptr ? receiver->metaObject()->className() : "?") + "]");
            } catch (...) {
                CrashLog::write("unknown exception in an event handler (ignored)");
            }
            return false;
        }
    };
}

namespace {
    // Ctrl + / Ctrl - / Ctrl 0 zoom whatever is zoomable under the pointer (a map, a chart picture, the recon map), as a PDF viewer does:
    // a wheel step is sent to the widget, so everything that zooms with the wheel zooms with the keys; 0 puts the picture back
    class ZoomKeys : public QObject {
    public:
        explicit ZoomKeys(QObject * parent) : QObject{parent} {}
        bool eventFilter(QObject *, QEvent * event) override {
            if (event->type() != QEvent::KeyPress) {
                return false;
            }
            const auto * key = static_cast<QKeyEvent *>(event);
            if (!(key->modifiers() & Qt::ControlModifier)) {
                return false;
            }
            if (key->key() == Qt::Key_N && (key->modifiers() & Qt::ShiftModifier)) {   // Ctrl+Shift+N: the Network window
                NetStatus::show(QApplication::activeWindow());
                return true;
            }
            const bool in = key->key() == Qt::Key_Plus || key->key() == Qt::Key_Equal, out = key->key() == Qt::Key_Minus, reset = key->key() == Qt::Key_0;
            if (!in && !out && !reset) {
                return false;
            }
            QWidget * target = QApplication::widgetAt(QCursor::pos());
            if (!target || target->window() != QApplication::activeWindow()) {   // the pointer is elsewhere: the middle of the active window
                const auto * w = QApplication::activeWindow();
                target = w ? w->childAt(w->rect().center()) : nullptr;
            }
            for (auto * w = target; w != nullptr; w = w->parentWidget()) {
                if (auto * recon = dynamic_cast<ReconMap *>(w)) {
                    if (reset) recon->resetZoom();
                    else send(w, target, in);
                    return true;
                }
                if (auto * image = dynamic_cast<ZoomImage *>(w)) {
                    if (reset) image->fitToViewport();
                    else send(w, target, in);
                    return true;
                }
                if (dynamic_cast<MapWidget *>(w)) {
                    if (!reset) send(w, target, in);
                    return true;
                }
            }
            return false;
        }
    private:
        static void send(QWidget * zoomable, QWidget * under, bool in) {
            const QPoint global = under->rect().contains(under->mapFromGlobal(QCursor::pos())) ? QCursor::pos() : under->mapToGlobal(under->rect().center());
            const QPoint local = under->mapFromGlobal(global);
            QWheelEvent wheel{local, global, {}, QPoint{0, in ? 120 : -120}, Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false};
            QApplication::sendEvent(under, &wheel);
            (void) zoomable;
        }
    };
}

#ifdef _WIN32
// A laptop with two GPUs (Intel and NVIDIA or AMD): the drivers give this program the strong one when it opens OpenGL (the offline background map, the Master Map shown through
// the GPU). Windows wakes that GPU only for a program that opens OpenGL, not for the rest of it.
extern "C" {
__declspec(dllexport) unsigned long NvOptimusEnablement = 1;
__declspec(dllexport) int AmdPowerXpressRequestHighPerformance = 1;
}
#endif

#ifdef Q_OS_LINUX
namespace {
    // A computer with two GPUs (the processor's and a graphics card: NVIDIA PRIME, or two Mesa ones): when the Master Map is shown through the GPU, its OpenGL goes to the card,
    // as Windows' drivers do on the program's word (NvOptimusEnablement above). Read before Qt starts (the drivers read these when OpenGL is first loaded), so from the settings
    // file itself. Nothing is changed when the map is not on the GPU (the card stays asleep), when the user has chosen with their own variables (prime-run sets them), or when there
    // is only one GPU. WXQT_GPU=default leaves it all to the system.
    void preferTheGraphicsCard() {
        if (qEnvironmentVariable("WXQT_GPU") == "default" || qEnvironmentVariableIsSet("__NV_PRIME_RENDER_OFFLOAD") || qEnvironmentVariableIsSet("__GLX_VENDOR_LIBRARY_NAME") ||
            qEnvironmentVariableIsSet("DRI_PRIME") || qEnvironmentVariable("QT_QPA_PLATFORM") == "offscreen") {
            return;
        }
        const auto config = qEnvironmentVariableIsSet("XDG_CONFIG_HOME") ? qEnvironmentVariable("XDG_CONFIG_HOME") : QDir::homePath() + "/.config";
        QFile file{config + "/wxqt/Runnerwxqt.conf"};
        if (!file.open(QIODevice::ReadOnly) || !QString::fromUtf8(file.readAll()).contains(QRegularExpression{"(^|\\n)MM_GPU=true\\s*(\\n|$)"})) {
            return;
        }
        const bool nvidiaCard = !QDir{"/proc/driver/nvidia/gpus"}.entryList(QDir::Dirs | QDir::NoDotAndDotDot).isEmpty();
        const bool nvidiaLibraries = QFile::exists("/usr/share/glvnd/egl_vendor.d/10_nvidia.json") || QFile::exists("/etc/glvnd/egl_vendor.d/10_nvidia.json");
        const auto renderNodes = QDir{"/dev/dri"}.entryList({"renderD*"}, QDir::System);
        if (renderNodes.size() < 2) {
            return;
        }
        if (nvidiaCard && nvidiaLibraries) {
            qputenv("__NV_PRIME_RENDER_OFFLOAD", "1");
            qputenv("__GLX_VENDOR_LIBRARY_NAME", "nvidia");
            qputenv("__VK_LAYER_NV_optimus", "NVIDIA_only");
        } else if (!nvidiaCard) {
            qputenv("DRI_PRIME", "1");   // (Mesa: the other GPU, the card)
        }
    }
}
#endif

int main(int argc, char * argv[]) {
#ifdef Q_OS_LINUX
    preferTheGraphicsCard();
#endif
    WxqtApplication a{argc, argv};
    bool debug = qEnvironmentVariable("WXQT_DEBUG") == "1";
    for (const auto& argument : a.arguments()) {
        debug = debug || argument == "--debug";
    }
    a.installEventFilter(new ZoomKeys{&a});
    {   // the user's own model files (*.model), read when the registry is first made: before anything asks for it
        const auto folder = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/models";
        QDir{}.mkpath(folder);
        GfsModels::setUserFolder(folder.toStdString());
    }
    if (!qEnvironmentVariableIsSet("WXQT_OPEN") && qEnvironmentVariable("QT_QPA_PLATFORM") != "offscreen") {   // the project's file of servers (section 20 of the plan): once a day, a few seconds after the start
        QTimer::singleShot(8000, &a, [] { Servers::refreshIfDue(); });
    }
    Cfs30Loader::registerLoader();   // the CFS's next 30 days against its normal as a Model Viewer model
    WpcPppLoader::registerLoader();   // the Weather Prediction Center's probabilistic precipitation portal as a Model Viewer model
    MrmsLoader::registerLoader();   // MRMS composite reflectivity as a Model Viewer model, to compare the models with what was observed
    Ec46Loader::registerLoader();   // the ECMWF's extended range (Open-Meteo) as a Model Viewer model
    SpcRefsLoader::registerLoader();   // SPC's REFS Zarr store as a Model Viewer model
    GfsRender::startCacheCleanup();   // the model field cache is tidied in the background, a few seconds in
    CrashLog::install(debug);
    MyApplication::onCreate();
    UtilityTheme::apply();
    a.setWindowIcon(QIcon{QString::fromStdString(GlobalVariables::imageDir) + "wx_launcher.png"});
    if (a.arguments().size() == 3 && a.arguments()[1] == "-r") {
        return a.exec();
    } else {
        MainWindow w;
        w.show();
        QObject::connect(&a, &QCoreApplication::aboutToQuit, &a, [] {
            AppState::quitting = true;   // queued background jobs skip their work
            // let the running ones finish now, while the application object still exists: a download that is still going when
            // it is destroyed corrupts memory
            QThreadPool::globalInstance()->waitForDone();
            CrashLog::write("---- wxqt closing normally ----");
        });
        // development aids (run with QT_QPA_PLATFORM=offscreen): WXQT_OPEN=<toolbar entry id, e.g. ntor.png> opens that
        // tool; WXQT_GRAB=<file.png>[,<milliseconds>] saves a picture of the newest tool window (else the main
        // window) and quits, so a screen can be checked without a display; WXQT_SIZE=<w>x<h> sizes the tool window first; WXQT_TAB=<n> picks a tab
        const auto extraLayers = [] (const QString& list) {
            std::vector<std::string> ids;
            for (const auto& id : list.split(',', Qt::SkipEmptyParts)) {
                ids.push_back(id.toStdString());
            }
            return ids.empty() ? std::vector<std::string>{"radar/mrms"} : ids;
        };
        QWidget * opened = nullptr;
        if (qEnvironmentVariableIsSet("WXQT_CHARTS_DUMP")) {   // (a development aid: every chart of a model, group|id|label, to stderr; WXQT_CHARTS_DUMP=<model>)
            const auto model = qEnvironmentVariable("WXQT_CHARTS_DUMP").toStdString();
            for (const auto& product : GfsChart::products()) {
                if (model == "*" || product.source == model) {
                    {
                    std::string lines;
                    for (const auto& set : product.contours) {
                        lines += (lines.empty() ? "" : ";") + (set.title.empty() ? set.key : set.title);
                    }
                    std::string barbs = product.barbU.empty() ? "" : "own";
                    for (const auto& set : product.barbSets) {
                        barbs += (barbs.empty() ? "" : ";") + set.name;
                    }
                    const auto levelOf = [&product] (const std::string& key) {
                        for (const auto& want : product.wants) {
                            if (want.key == key) {
                                return want.variable + "@" + want.level;
                            }
                        }
                        return std::string{};
                    };
                    std::string wants, contourAt, barbAt;
                    for (const auto& want : product.wants) {
                        wants += (wants.empty() ? "" : ",") + want.key + "=" + want.variable + "@" + want.level;
                    }
                    for (const auto& set : product.contours) {
                        contourAt += (contourAt.empty() ? "" : ";") + levelOf(set.key);
                    }
                    barbAt = product.barbU.empty() ? "" : levelOf(product.barbU);
                    for (const auto& set : product.barbSets) {
                        barbAt += (barbAt.empty() ? "" : ";") + levelOf(set.u);
                    }
                    std::fprintf(stderr, "LEVELS %s|%s|%s|%s|%s\n", product.source.c_str(), product.id.c_str(), wants.c_str(), contourAt.c_str(), barbAt.c_str());
                    {   // the member picker's choices for the chart
                        std::string choices;
                        for (const auto& choice : GfsChart::memberChoices(product, "")) {
                            choices += (choices.empty() ? "" : ",") + choice.value + "=" + choice.label;
                        }
                        if (!choices.empty()) {
                            std::fprintf(stderr, "MEMBERS %s|%s|%s\n", product.source.c_str(), product.id.c_str(), choices.c_str());
                        }
                    }
                    std::fprintf(stderr, "CHART %s|%s|%s|%s|%s|%s|%s|%s|%d\n", product.source.c_str(), GfsChart::category(product).c_str(), product.id.c_str(), product.label.c_str(), product.linesOnly ? "" : (product.fillTitle.empty() && product.fillTitleFor ? product.fillTitleFor(12) : product.fillTitle).c_str(), lines.c_str(), barbs.c_str(), product.streamU.empty() ? "" : "streamlines", static_cast<int>(product.overlays.size()));
                }
                }
            }
            for (const auto& choice : GfsChart::overlayChoices(model)) {
                std::fprintf(stderr, "CHECK %s|%s|%s\n", choice.group.c_str(), choice.id.c_str(), choice.label.c_str());
            }
            std::fflush(stderr);
            std::_Exit(0);   // (the list is all that was asked for: the program does not stay open)
        }
        if (qEnvironmentVariableIsSet("WXQT_TOOLBAR_DUMP")) {   // (a development aid: the toolbar's groups and their entries, to stderr)
            for (const auto& group : ToolbarGroups::groups()) {
                std::fprintf(stderr, "GROUP %s:", group.name.c_str());
                for (const auto& id : group.ids) {
                    std::fprintf(stderr, " %s", id.c_str());
                }
                std::fprintf(stderr, "\n");
            }
        }
        if (!qEnvironmentVariableIsSet("WXQT_OPEN") && StarterViewer::atStart()) {
            new StarterViewer{&w};
        }
        if (const auto route = qEnvironmentVariable("WXQT_OPEN"); !route.isEmpty()) {
            const auto before = QApplication::topLevelWidgets();
            if (route.startsWith("mrmsat:")) {   // WXQT_OPEN=mrmsat:<yyyyMMddHHmm UTC>[:lat:lon:km[:layer,layer]]: the master map at that time, MRMS (or the layers named) only
                const auto parts = route.split(':');
                auto * map = new MasterMapViewer{&w};
                auto when = QDateTime::fromString(parts.value(1), "yyyyMMddHHmm");
                when.setTimeZone(QTimeZone::utc());
                map->openAt(when, parts.value(2, "35.3").toDouble(), parts.value(3, "-97.5").toDouble(), parts.value(4, "300").toDouble(), extraLayers(parts.value(5)));
                if (const auto out = qEnvironmentVariable("WXQT_EXPORT_PNG"); !out.isEmpty()) {   // WXQT_EXPORT_PNG=<file> [WXQT_EXPORT_ACIS=<measure id>]: the map saved after WXQT_EXPORT_MS (a picture; the ACIS context under it when asked)
                    QTimer::singleShot(qEnvironmentVariableIntValue("WXQT_EXPORT_MS") > 0 ? qEnvironmentVariableIntValue("WXQT_EXPORT_MS") : 20000, map, [map, out] { map->exportWithContext(out, qEnvironmentVariable("WXQT_EXPORT_ACIS").toStdString(), qEnvironmentVariable("WXQT_EXPORT_OFFICE").toStdString()); });
                }
            } else if (route.startsWith("mcexport:")) {   // WXQT_OPEN=mcexport:<yyyyMMddHH UTC>:<lat>:<lon>:<km>:<out.png>[:PREF=value...]: the master map with the model chart, and, after a while, its titled export
                const auto parts = route.split(':');
                for (int i = 6; i < parts.size(); i++) {   // further parts: "PREF=value" of the chart layer (MM_MODELCHART_MODEL, _PARAM, _OVERLAYS)
                    const auto pair = parts[i].split('=');
                    if (pair.size() == 2) {
                        Utility::writePref(pair[0].toStdString(), QString{pair[1]}.replace('|', ':').toStdString());   // (a '|' stands for a ':' in a value: MM_MODELCHART_CROSS=SPCPOST|thunder_4hr)
                    }
                }
                auto * map = new MasterMapViewer{&w};
                auto when = QDateTime::fromString(parts.value(1), "yyyyMMddHH");
                when.setTimeZone(QTimeZone::utc());
                map->openAt(when, parts.value(2, "39").toDouble(), parts.value(3, "-98").toDouble(), parts.value(4, "2200").toDouble(), {"model/chart"});
                const QString out = parts.value(5, "/tmp/mcexport.png");
                QTimer::singleShot(40000, map, [map, out] {
                    std::string problem;
                    qWarning("mcexport: %s %s", map->saveModelChart(out, problem) ? "saved" : "failed:", problem.c_str());
                });
            } else if (route.startsWith("goesat:")) {   // WXQT_OPEN=goesat:<yyyyMMddHHmm UTC>: the master map at that time with the GOES history layer
                const auto parts = route.split(':');
                auto * map = new MasterMapViewer{&w};
                auto when = QDateTime::fromString(parts.value(1), "yyyyMMddHHmm");
                when.setTimeZone(QTimeZone::utc());
                map->openAt(when, 37.0, -97.0, 900.0, {"satellite/goes-history"});
            } else if (route.startsWith("sun:")) {   // WXQT_OPEN=sun:<out.png>[:width]: the labelled Sun picture saved, then the program goes on
                const auto parts = route.split(':');
                UtilitySun::labelled(parts.value(2, "900").toInt()).save(parts.value(1));
            } else if (route.startsWith("chart:")) {   // WXQT_OPEN=chart:<model>:<chart id>:<hour>:<out.png>[:<sector>[:<cycle yyyyMMddHH>]]: (a sector id with a colon, LOCAL:lat,lon,km,name or BOX:w,s,e,n, is written with a slash: LOCAL/37,-94.6,600,x) one model chart drawn with the program's own settings and saved, then the program quits (exit 1 and the error on stderr when it could not be drawn)
                const auto parts = route.split(':');
                GfsRender::Session session;
                std::string error;
                const auto cycle = parts.value(6).toStdString();
                const auto bytes = GfsRender::png(session, parts.value(1).toStdString(), parts.value(2).toStdString(), parts.value(5, "CONUS").replace('/', ':').toStdString(), cycle, parts.value(3).toInt(), {}, error, nullptr);
                bool saved = false;
                if (!bytes.isEmpty()) {
                    QFile out{parts.value(4)};
                    saved = out.open(QIODevice::WriteOnly) && out.write(bytes) == bytes.size();
                }
                fprintf(stderr, "MAGCHART %s %s F%d %s %s\n", parts.value(1).toUtf8().constData(), parts.value(2).toUtf8().constData(), parts.value(3).toInt(), saved ? "ok" : "FAILED", error.c_str());
                QTimer::singleShot(100, [saved] { QApplication::exit(saved ? 0 : 1); });
            } else if (route.startsWith("chartbench:")) {   // WXQT_OPEN=chartbench:<out.csv>[:<models, comma separated, or *>[:<charts per group>[:<hour>]]]: the chart benchmark (ChartBench.h), then the program quits
                const auto parts = route.split(':');
                ChartBench::Plan plan;
                plan.out = parts.value(1).toStdString();
                for (const auto& model : parts.value(2, "*").split(',', Qt::SkipEmptyParts)) {
                    if (model != "*") {
                        plan.models.push_back(model.toStdString());
                    }
                }
                plan.perGroup = std::max(1, parts.value(3, "1").toInt());
                plan.hour = parts.value(4, "24").toInt();
                plan.modes = qEnvironmentVariable("WXQT_CHARTBENCH_MODES").toStdString();       // (e.g. "first,viewer")
                plan.pictures = qEnvironmentVariable("WXQT_CHARTBENCH_PICTURES").toStdString(); // (a folder for the Model Viewer pictures)
                plan.runs = qEnvironmentVariable("WXQT_CHARTBENCH_RUNS").toStdString();         // (the runs drawn: the same in a second pass)
                std::thread{[plan] {
                    ChartBench::run(plan);
                    QMetaObject::invokeMethod(qApp, [] { QApplication::exit(0); }, Qt::QueuedConnection);
                }}.detach();
            } else if (route == "solarfleet") {   // WXQT_OPEN=solarfleet: the plan view of the spacecraft that watch the Sun
                new SolarFleetViewer{&w};
            } else if (route == "sunviewer" || route.startsWith("sunviewer:")) {   // WXQT_OPEN=sunviewer[:<picture number>]: the Sun window with the hover on its regions, on that picture of its list
                auto * sun = new SunViewer{&w};
                if (route.startsWith("sunviewer:")) {
                    sun->choose(route.section(':', 1, 1).toInt());
                }
            } else if (route == "outages") {   // WXQT_OPEN=outages: the power outage table (ODIN)
                new OutageDashboard{&w};
            } else if (route == "tooltip") {   // WXQT_OPEN=tooltip WXQT_GRAB=<file.png>: a long tooltip as it is shown (a hover is sent to a label), the tip saved
                auto * label = new QLabel{"Pointer here", &w};
                label->setToolTip("POD: the observed echoes the model had. FAR: the model's echoes that were not observed. CSI: hits over hits, misses and false alarms. Bias: the model's echo area over the observed one. FSS: Fractions Skill Score over a window of that size (1 is perfect; a storm a little off still counts).");
                label->setGeometry(10, 10, 200, 30);
                label->show();
                QTimer::singleShot(800, label, [label] {
                    QHelpEvent hover{QEvent::ToolTip, QPoint{5, 5}, label->mapToGlobal(QPoint{5, 5})};
                    QApplication::sendEvent(label, &hover);
                });
                QTimer::singleShot(1800, label, [] {
                    for (auto * widget : QApplication::allWidgets()) {
                        if (widget->isVisible() && QString{widget->metaObject()->className()} == "QTipLabel") {
                            widget->grab().save(qEnvironmentVariable("WXQT_GRAB").section(',', 0, 0) + ".tip.png");
                        }
                    }
                });
            } else if (route == "niceoverview") {   // WXQT_OPEN=niceoverview: the Nice weather outlook, days 1-8 (WXQT_GRAB with a long wait: the eight days are made one after another)
                OutlookNav::open(&w, OutlookNav::NiceOverview, 0);
            } else if (route.startsWith("nicepage:")) {   // WXQT_OPEN=nicepage:<day 1-8>:<fx>:<fy>: the Nice weather page of that day, and (after WXQT_WAIT seconds) the read-out at that point of the picture
                const auto parts = route.split(':');
                OutlookNav::open(&w, OutlookNav::NiceDay, std::max(0, parts.value(1, "1").toInt() - 1));
                QTimer::singleShot(std::max(10, qEnvironmentVariableIntValue("WXQT_WAIT")) * 1000, &w, [parts] {
                    for (auto * widget : QApplication::allWidgets()) {
                        if (auto * page = dynamic_cast<NiceWeatherOutlook *>(widget)) {
                            page->hoverAt(parts.value(2, "0.5").toDouble(), parts.value(3, "0.5").toDouble());
                        }
                    }
                });
            } else if (route == "nicecache") {   // WXQT_OPEN=nicecache: makes days 1 to 3 of the Nice weather outlook, each twice, and says how long each took (the second is the cache's)
                for (int day = 0; day < 3; day++) {
                    for (int again = 0; again < 2; again++) {
                        std::string error;
                        QElapsedTimer clock;
                        clock.start();
                        const auto made = NiceWeatherCache::make(day, error);
                        std::fprintf(stderr, "NICECACHE day %d %s: %lld ms %s%s\n", day + 1, again == 0 ? "first" : "second", static_cast<long long>(clock.elapsed()), made ? "ok" : "FAILED ", error.c_str());
                    }
                }
            } else if (route.startsWith("nbmpoint:")) {   // WXQT_OPEN=nbmpoint:<lat>:<lon>: the extended forecast table of that place from the NBM bulletins (the columns to stderr)
                const auto parts = route.split(':');
                QElapsedTimer clock;
                clock.start();
                const auto grid = UtilityForecastPoint::fetch(parts.value(1).toDouble(), parts.value(2).toDouble());
                const auto table = NbmText::fetch(grid);
                std::fprintf(stderr, "NBMPOINT %s %s %s: %zu columns in %lld ms %s\n", table.ok ? "ok" : "FAILED", table.station.c_str(), table.name.c_str(), table.columns.size(), static_cast<long long>(clock.elapsed()), table.error.c_str());
                for (const auto& c : table.columns) {
                    std::fprintf(stderr, "NBMCOL %s %s %s TMP %d DPT %d SKY %d WDR %d WSP %d GST %d P12 %d TSD %d TXN %d\n", QDateTime::fromSecsSinceEpoch(c.time, QTimeZone::utc()).toString("ddd dd HH'Z'").toStdString().c_str(), c.source.c_str(), "", c.get("TMP"), c.get("DPT"), c.get("SKY"), c.get("WDR"), c.get("WSP"), c.get("GST"), c.get("P12"), c.get("TSD"), c.get("TXN"));
                }
            } else if (route.startsWith("extpoint:")) {   // WXQT_OPEN=extpoint:<lat>:<lon>: the forecast point window of that place on its Extended tab (WXQT_GRAB for a picture)
                const auto parts = route.split(':');
                auto data = std::make_shared<UtilityForecastPoint::Data>(UtilityForecastPoint::fetch(parts.value(1).toDouble(), parts.value(2).toDouble()));
                auto * viewer = new ForecastPointViewer{&w, data};
                QTimer::singleShot(1500, viewer, [viewer] { viewer->showExtended(); });
                if (qEnvironmentVariableIsSet("WXQT_EXTCOLUMN")) {   // WXQT_EXTCOLUMN=<n>: 40 s in, the n-th column of the Extended tab is clicked (its map beside the table)
                    const int columnWanted = qEnvironmentVariableIntValue("WXQT_EXTCOLUMN");
                    QTimer::singleShot(qEnvironmentVariableIntValue("WXQT_EXTCOLUMN_MS") > 0 ? qEnvironmentVariableIntValue("WXQT_EXTCOLUMN_MS") : 40000, viewer, [viewer, columnWanted] {
                        for (auto * widget : viewer->findChildren<QWidget *>()) {   // (the page has no Q_OBJECT: found by a cast)
                            if (auto * page = dynamic_cast<ForecastPointExtended *>(widget)) {
                                page->pickColumn(columnWanted);
                                fprintf(stderr, "extpoint: column %d picked\n", columnWanted);
                                break;
                            }
                        }
                    });
                }
                if (const auto pick = qEnvironmentVariable("WXQT_EXTPICK"); !pick.isEmpty()) {   // WXQT_EXTPICK=<yyyyMMddHH UTC>: then the button for that time
                    auto when = QDateTime::fromString(pick, "yyyyMMddHH");
                    when.setTimeZone(QTimeZone::utc());
                    QTimer::singleShot(4000, viewer, [viewer, when] { viewer->openSynoptic(when); });
                }
            } else if (route.startsWith("homeclick:")) {   // WXQT_OPEN=homeclick:<home thumbnail token, e.g. RTMA_SECOND>: what a click on that home picture opens
                w.clickPicture(route.section(':', 1, 1).toStdString());
            } else if (route.startsWith("subhourly:")) {   // WXQT_OPEN=subhourly:<RRFS|HRRR>[:<run yyyyMMddHH>][:<to minutes>]: the 15 minute surface fields window, drawing 15 minutes to that lead in four panes
                const auto parts = route.split(':');
                auto * sub = new SubhourlyViewer{&w, parts.value(1).toStdString(), "CONUS", parts.value(2).toStdString(), {"sim_radar_comp", "2m_temp_10m_wnd", "10m_wnd_gust", "visibility"}};
                sub->setLeads(15, parts.value(3, "120").toInt());
                if (const auto barbs = qEnvironmentVariable("WXQT_PANE_BARBS"); !barbs.isEmpty()) {   // WXQT_PANE_BARBS=<pane 0-3>:<barbs id>: that pane draws with those barbs
                    sub->setBarbs(static_cast<size_t>(barbs.section(':', 0, 0).toInt()), barbs.section(':', 1, 1).toStdString());
                }
                QTimer::singleShot(25000, sub, [sub] { sub->draw(); });
                QTimer::singleShot(55000, sub, [sub] { sub->hoverAt(0.5, 0.45); });
            } else if (route.startsWith("rulatest:")) {   // WXQT_OPEN=rulatest:<chart>: the 15 minute analysis window as a home RTMA picture's click opens it
                SubhourlyViewer::openLatestAnalysis(&w, route.section(':', 1, 1).toStdString());
            } else if (route.startsWith("rangeloop:")) {   // WXQT_OPEN=rangeloop:<hours back>:<charts 1-4>[:<region -AK|-HI|-PR|-GU>]: the RTMA / URMA loop window, drawing that many hours up to the newest RTMA hour
                const auto parts = route.split(':');
                const auto last = QDateTime::currentDateTimeUtc().addSecs(-3600);
                const auto to = QDateTime{last.date(), QTime{last.time().hour(), 0}, QTimeZone::utc()};
                std::vector<std::string> charts;
                for (const auto * id : {"2m_temp_10m_wnd", "2m_dewp_10m_wnd", "10m_wnd_gust", "total_cloud_cover"}) {
                    if (static_cast<int>(charts.size()) < parts.value(2, "1").toInt()) {
                        charts.push_back(id);
                    }
                }
                const auto region = parts.value(3).toStdString();
                auto * loop = new AnalysisLoop{&w, region == "-AK" ? "ALASKA" : region == "-HI" ? "HAWAII-ISLANDS" : region == "-PR" ? "PUERTO-RICO" : region == "-GU" ? "GUAM" : "CONUS", charts, to.addSecs(-parts.value(1, "6").toInt() * 3600), to, region};
                QTimer::singleShot(500, loop, [loop] { loop->draw(); });
                QTimer::singleShot(35000, loop, [loop] { loop->hoverAt(0.5, 0.45); std::fprintf(stderr, "LOOPSIZE %d x %d\n", loop->firstPictureSize().width(), loop->firstPictureSize().height()); });
            } else if (route == "abpgext") {   // WXQT_OPEN=abpgext: the extended (days 6-14) analog guidance window
                new AbpgExtended{&w};
            } else if (route == "product") {   // WXQT_OPEN=product WXQT_PRODUCT_IMAGE=<url> WXQT_PRODUCT_TEXT=<url>: the text-and-picture window
                new ProductViewer{&w, "Product", qEnvironmentVariable("WXQT_PRODUCT_IMAGE").toStdString(), "", qEnvironmentVariable("WXQT_PRODUCT_TEXT").toStdString()};
            } else if (route.startsWith("watchprob:")) {   // WXQT_OPEN=watchprob:<number>[:<number>...]: the watch probabilities table
                std::vector<WatchProbabilityViewer::Watch> list;
                for (const auto& n : route.split(':').mid(1)) {
                    list.push_back({n.toInt(), "Watch " + n, 0});
                }
                new WatchProbabilityViewer{&w, list};
            } else if (route == "riverforecast") {   // WXQT_OPEN=riverforecast: the table of gauges forecast to reach action stage (with WXQT_TABLE_OUT=<stem> the export files are written)
                auto * list = new RiverForecastList{&w};
                if (!qEnvironmentVariable("WXQT_TABLE_OUT").isEmpty()) {
                    QTimer::singleShot(qEnvironmentVariableIntValue("WXQT_TABLE_DELAY") > 0 ? qEnvironmentVariableIntValue("WXQT_TABLE_DELAY") : 20000, list, [list] { QMetaObject::invokeMethod(list, [list] { list->exportNow(); }); });
                }
            } else if (route == "feed") {   // WXQT_OPEN=feed: the daily feature window (the Iowa Environmental Mesonet)
                new FeedViewer{&w, FeedViewer::iem()};
            } else if (route == "ahd") {   // WXQT_OPEN=ahd: the Area Hydrologic Discussion window
                new AhdViewer{&w};
            } else if (route == "radar") {   // WXQT_OPEN=radar: the radar doorway (the master map at the current location with MRMS, warnings and discussions)
                MasterMapViewer::openRadar(&w);
            } else if (route.startsWith("starter:")) {   // WXQT_OPEN=starter:<view id>:<map | number of the set of charts>: that part of a starter view, as its button opens it
                std::vector<std::string> problems;
                for (const auto& view : StarterViews::all(problems)) {
                    if (view.id == route.section(':', 1, 1).toStdString()) {
                        if (const auto part = route.section(':', 2, 2); part == "map") {
                            StarterViewer::openMap(&w, view, false);
                        } else {
                            StarterViewer::openCharts(&w, view, part.toUInt(), false);
                        }
                    }
                }
                for (const auto save : {true, false}) {   // WXQT_VIEW_SAVE=<name>: the Model Viewer's screen as a saved view after 12 seconds; WXQT_VIEW_SHOW=<name>: a saved view shown after 6
                    if (const auto name = qEnvironmentVariable(save ? "WXQT_VIEW_SAVE" : "WXQT_VIEW_SHOW"); !name.isEmpty()) {
                        QTimer::singleShot(save ? 12000 : 6000, &w, [name, save] {
                            for (auto * widget : QApplication::allWidgets()) {
                                if (auto * viewer = dynamic_cast<ModelViewer *>(widget); viewer != nullptr && save) {
                                    viewer->saveViewAs(name.toStdString());
                                } else if (viewer != nullptr && !viewer->showView(name.toStdString())) {
                                    std::fprintf(stderr, "VIEW none of that name\n");
                                }
                            }
                        });
                    }
                }
                if (const auto name = qEnvironmentVariable("WXQT_STARTER_KEEP"); !name.isEmpty()) {   // WXQT_STARTER_KEEP=<name>: what it opened kept as a view of that name after 12 seconds
                    QTimer::singleShot(12000, &w, [name] {
                        for (auto * widget : QApplication::allWidgets()) {
                            QString error;
                            if (const auto * map = dynamic_cast<MasterMapViewer *>(widget)) {
                                StarterViewer::keepAs(name.toStdString(), map->starterPart(), error);
                            } else if (const auto * viewer = dynamic_cast<ModelViewer *>(widget)) {
                                StarterViewer::keepAs(name.toStdString(), viewer->starterPart(), error);
                            }
                            if (!error.isEmpty()) {
                                std::fprintf(stderr, "STARTER %s\n", qPrintable(error));
                            }
                        }
                    });
                }
            } else if (route == "notices") {   // WXQT_OPEN=notices [WXQT_NOTICES_PNG=<file>]: the NWS notices window (its picture after 8 seconds)
                auto * notices = new NwsNoticesViewer{&w};
                if (const auto file = qEnvironmentVariable("WXQT_NOTICES_PNG"); !file.isEmpty()) {
                    QTimer::singleShot(8000, notices, [notices, file] { notices->grab().save(file); });
                }
            } else if (route.startsWith("verify:")) {   // WXQT_OPEN=verify:<model>:<chart>:<yyyyMMddHH UTC>[:sector]: the MRMS verification window at that time, compared at once (WXQT_VERIFY_PNG=<file>: its picture after WXQT_VERIFY_MS ms)
                qputenv("WXQT_VERIFY_GO", "1");
                auto valid = QDateTime::fromString(route.section(':', 3, 3), "yyyyMMddHH");
                valid.setTimeZone(QTimeZone::utc());
                new MrmsVerifyViewer{&w, route.section(':', 1, 1).toStdString(), route.section(':', 2, 2).toStdString(), route.section(':', 4, 4).isEmpty() ? "CONUS" : route.section(':', 4, 4).toStdString(),
                                     valid};
            } else if (route.startsWith("phase:")) {   // WXQT_OPEN=phase:<model>:<lat>:<lon>[:<atcf id>]: the phase space window of a storm at that place in that model
                const auto parts = route.split(':');
                auto * viewer = PhaseViewer::pick(&w, parts.value(4).isEmpty() ? "test" : parts.value(4).toStdString(), parts.value(2, "15").toDouble(), parts.value(3, "-60").toDouble(), parts.value(1, "GFS").toStdString(), parts.value(4).toStdString());
                for (const auto& extra : qEnvironmentVariable("WXQT_PHASE_EXTRA").split('|', Qt::SkipEmptyParts)) {   // WXQT_PHASE_EXTRA="lat lon name|lat lon name": more systems to compare
                    const auto f = extra.split(' ', Qt::SkipEmptyParts);
                    if (f.size() >= 3) {
                        PhaseViewer::pick(&w, f.mid(2).join(' ').toStdString(), f[0].toDouble(), f[1].toDouble());
                    }
                }
                (void) viewer;
            } else if (route.startsWith("modelat:")) {   // WXQT_OPEN=modelat:<model>:<yyyyMMddHHmm UTC>[:<chart id>[:<area id, : written _>]]: the Model Viewer on that model at the run and hour of that time
                const auto parts = route.split(':');
                auto when = QDateTime::fromString(parts.value(2), "yyyyMMddHHmm");
                when.setTimeZone(QTimeZone::utc());
                ChartSelection chosen;   // WXQT_CROSS=<model>:<chart id> (WXQT_CROSS_FADE=1): another model's field over the chart, as the layer's "Another model's field ..." sets it
                if (const auto cross = qEnvironmentVariable("WXQT_CROSS"); cross.contains(':')) {
                    chosen.model = parts.value(1).toStdString();
                    chosen.param = parts.value(3).toStdString();
                    chosen.sector = parts.value(4).replace('_', ':').toStdString();
                    chosen.valid = when;
                    chosen.crossFill = cross.toStdString();
                    chosen.fadeFill = qEnvironmentVariableIsSet("WXQT_CROSS_FADE");
                }
                auto * models = MasterMapViewer::openModels(&w, parts.value(1).toStdString(), parts.value(3).toStdString(), parts.value(4).replace('_', ':').toStdString(), when, chosen);
                if (const auto out = qEnvironmentVariable("WXQT_WORLD_EXPORT"); !out.isEmpty() && models != nullptr) {   // WXQT_WORLD_EXPORT=<file.png>[,north|south|equal] (WXQT_POLAR_REACH=<latitude>, WXQT_WORLD_WIDTH): the whole world with the chart, as the polar vortex chart is, after a while
                    const auto kind = out.section(',', 1, 1);
                    const auto projection = kind == "south" ? GlobeMapView::Projection::PolarSouth : kind == "equal" ? GlobeMapView::Projection::EqualEarth : GlobeMapView::Projection::PolarNorth;
                    if (GlobeMapView::isPolar(projection)) {
                        GlobeMapView::setPolarFrame(qEnvironmentVariableIntValue("WXQT_POLAR_REACH") > 0 ? qEnvironmentVariableIntValue("WXQT_POLAR_REACH") : 20, qEnvironmentVariableIntValue("WXQT_POLAR_WIDE") > 0);
                    }
                    QTimer::singleShot(qEnvironmentVariableIntValue("WXQT_EXPORT_MS") > 0 ? qEnvironmentVariableIntValue("WXQT_EXPORT_MS") : 25000, models, [models, out, projection] {
                        models->exportWorldTo(out.section(',', 0, 0), projection, 0.0, qEnvironmentVariableIntValue("WXQT_WORLD_WIDTH") > 0 ? qEnvironmentVariableIntValue("WXQT_WORLD_WIDTH") : 1600, false, qEnvironmentVariableIntValue("WXQT_GRATICULE") > 0);
                        QTimer::singleShot(3000, qApp, &QCoreApplication::quit);
                    });
                }
            } else if (route == "events" && !qEnvironmentVariable("WXQT_KEEP").isEmpty()) {   // WXQT_OPEN=events WXQT_KEEP=1: the first saved event is selected and its offline copy is made
                auto * viewer = new EventsViewer{&w};
                QTimer::singleShot(1500, viewer, [viewer] {
                    for (auto * list : viewer->findChildren<QListWidget *>()) { list->setCurrentRow(0); }
                    for (auto * button : viewer->findChildren<QPushButton *>()) { if (button->text() == "Keep offline") { button->click(); } }
                });
            } else if (route == "events") {   // WXQT_OPEN=events: the history page
                new EventsViewer{&w};
            } else if (route.startsWith("cursorat:")) {   // WXQT_OPEN=cursorat:<yyyyMMddHHmm>:<yyyyMMddHHmm>: a master map (GOES history) opened at the first time, the history cursor moved to the second after 4 s
                const auto parts = route.split(':');
                auto * map = new MasterMapViewer{&w};
                auto first = QDateTime::fromString(parts.value(1), "yyyyMMddHHmm");
                first.setTimeZone(QTimeZone::utc());
                auto second = QDateTime::fromString(parts.value(2), "yyyyMMddHHmm");
                second.setTimeZone(QTimeZone::utc());
                map->openAt(first, 37.0, -97.0, 900.0, {"satellite/goes-history"});
                QTimer::singleShot(4000, map, [second] { HistoryCursor::get().set(second, "test", nullptr); });
            } else if (route == "catalog") {   // WXQT_OPEN=catalog: the history page's catalog of tornado outbreaks
                auto * viewer = new EventsViewer{&w};
                viewer->openCatalog();
                if (const auto kind = qEnvironmentVariable("WXQT_KIND"); !kind.isEmpty()) {   // WXQT_KIND=<n>: the catalog of that number (0 tornadoes, 1 biggest days, 2 storms); WXQT_WHAT=<n> its measure
                    for (auto * dialog : viewer->findChildren<QDialog *>()) {
                        if (auto * box = dialog->findChild<QComboBox *>()) {
                            if (const auto what = qEnvironmentVariable("WXQT_WHAT"); !what.isEmpty()) {
                                const auto boxes = dialog->findChildren<QComboBox *>();
                                if (boxes.size() > 1) {
                                    boxes[1]->blockSignals(true);
                                }
                            }
                            box->setCurrentIndex(kind.toInt());
                        }
                    }
                }
                if (const auto file = qEnvironmentVariable("WXQT_PICKER_PNG"); !file.isEmpty()) {   // a picture of the catalog dialog itself, after WXQT_WAIT seconds (the database is read first)
                    for (auto * dialog : viewer->findChildren<QDialog *>()) {
                        QTimer::singleShot(qEnvironmentVariableIntValue("WXQT_WAIT") * 1000, dialog, [dialog, file] { dialog->grab().save(file); });
                    }
                }
            } else if (route.startsWith("colsound:")) {   // WXQT_OPEN=colsound:<model>:<yyyyMMddHH>:<hour>:<lat>:<lon>: the sounding of that model's column over the point
                const auto parts = route.split(':');
                GfsRender::Session session;
                SoundingProfile profile;
                std::string problem;
                const bool ok = GfsRender::columnProfile(session, parts.value(1).toStdString(), parts.value(2).toStdString(), parts.value(3).toInt(), parts.value(4).toDouble(), parts.value(5).toDouble(), profile, problem);
                qWarning("colsound: %s %zu levels %s", ok ? "ok" : "failed", profile.size(), problem.c_str());
                for (size_t i = 0; i < profile.size(); i++) {
                    qWarning("  p %.0f h %.0f t %.1f td %.1f wd %.0f ws %.1f", profile.pres[i], profile.hght[i], profile.tmpc[i], profile.dwpc[i], profile.wdir[i], profile.wspd[i]);
                }
                if (ok) {
                    new SoundingViewer{&w, profile, "test column"};
                }
            } else if (route.startsWith("raobsound:")) {   // WXQT_OPEN=raobsound:<station>:<yyyyMMddHH UTC>: the observed balloon sounding from the archive
                const auto parts = route.split(':');
                auto when = QDateTime::fromString(parts.value(2), "yyyyMMddHH");
                when.setTimeZone(QTimeZone::utc());
                SoundingProfile profile;
                std::string problem;
                const bool ok = UpperAirLayer::fetchProfile(parts.value(1).toStdString(), static_cast<long>(when.toSecsSinceEpoch()), profile, problem);
                qWarning("raobsound: %s %zu levels %s", ok ? "ok" : "failed", profile.size(), problem.c_str());
                if (ok) {
                    new SoundingViewer{&w, profile, "observed " + parts.value(1).toStdString()};
                }
            } else if (route.startsWith("idxprobe:")) {   // WXQT_OPEN=idxprobe:<model>:<url of an index handled by CfsArchiveIndex>: the index text it makes, and the model's chart ids
                const auto parts = route.split(':');
                const auto text = CfsArchiveIndex::index(route.section(':', 2).toStdString());
                qWarning("idxprobe: %d bytes\n%s", static_cast<int>(text.size()), text.constData());
                std::string ids;
                for (const auto& product : GfsChart::products()) {
                    if (product.source == parts.value(1).toStdString()) {
                        ids += product.id + " ";
                    }
                }
                qWarning("idxprobe charts: %s", ids.c_str());
            } else if (route.startsWith("temphist:")) {   // WXQT_OPEN=temphist:<lat>:<lon>[:<yyyyMMdd up to>]: the temperature history window
                const auto parts = route.split(':');
                (new TempHistoryViewer{&w, parts.value(1).toDouble(), parts.value(2).toDouble(), QDate::fromString(parts.value(3), "yyyyMMdd"), parts.value(4) == "station"})->setMetric(parts.value(5).toInt());
            } else if (route.startsWith("globemap:")) {   // WXQT_OPEN=globemap:<yyyyMMddHHmm UTC>:<lat>:<lon>:<km>:<layer,layer>: the master map in globe mode
                const auto parts = route.split(':');
                auto * map = new MasterMapViewer{&w};
                auto when = QDateTime::fromString(parts.value(1), "yyyyMMddHHmm");
                when.setTimeZone(QTimeZone::utc());
                map->openAt(when, parts.value(2).toDouble(), parts.value(3).toDouble(), parts.value(4).toDouble(), extraLayers(parts.value(5)));
                const auto projection = parts.value(6) == "robinson" ? GlobeMapView::Projection::Robinson : parts.value(6) == "equal" ? GlobeMapView::Projection::EqualEarth : parts.value(6) == "mollweide" ? GlobeMapView::Projection::Mollweide : parts.value(6) == "north" ? GlobeMapView::Projection::PolarNorth : parts.value(6) == "south" ? GlobeMapView::Projection::PolarSouth : GlobeMapView::Projection::Globe;
                map->setGlobe(projection == GlobeMapView::Projection::Globe);
                if (qEnvironmentVariableIsSet("WXQT_GLOBE_HOVER")) {   // WXQT_GLOBE_HOVER=<seconds>: then a mouse move to the middle of the globe, and the hover text to stderr
                    QTimer::singleShot(qEnvironmentVariableIntValue("WXQT_GLOBE_HOVER") * 1000, map, [map] { map->globeHoverProbe(); });
                }
                if (const auto area = qEnvironmentVariable("WXQT_AREA"); !area.isEmpty()) {   // WXQT_AREA=<id>[,go]: the area previewed on the globe (as the area picker does on hover) after a while
                    QTimer::singleShot(8000, map, [map, area] { map->previewArea(area.section(',', 0, 0).toStdString(), area.endsWith(",go")); });
                }
                if (parts.value(7) == "export") {   // globemap:...:<globe|equal|mollweide>:export:<out.png>:<center lon>: also the whole world as a picture, after a while
                    const QString out = parts.value(8);
                    const double centre = parts.value(9).toDouble();
                    if (GlobeMapView::isPolar(projection)) {   // WXQT_POLAR_REACH=<latitude> WXQT_POLAR_WIDE=1
                        GlobeMapView::setPolarFrame(qEnvironmentVariableIntValue("WXQT_POLAR_REACH") > 0 ? qEnvironmentVariableIntValue("WXQT_POLAR_REACH") : 20, qEnvironmentVariableIntValue("WXQT_POLAR_WIDE") > 0);
                    }
                    QTimer::singleShot(20000, map, [map, out, projection, centre] { map->exportWorldTo(out, projection == GlobeMapView::Projection::Globe ? GlobeMapView::Projection::EqualEarth : projection, centre, qEnvironmentVariableIntValue("WXQT_WORLD_WIDTH") > 0 ? qEnvironmentVariableIntValue("WXQT_WORLD_WIDTH") : 3000, qEnvironmentVariableIntValue("WXQT_WORLD_HIGH") > 0, qEnvironmentVariableIntValue("WXQT_GRATICULE") > 0); });
                }
            } else if (route.startsWith("seamcheck:")) {   // WXQT_OPEN=seamcheck:<chart>:<model,model>:<yyyyMMddHH UTC>: where each model's fill (and wind) grid has no value along a sweep of longitudes (a gap in the wrap), then quits
                const auto parts = route.split(':');
                auto when = QDateTime::fromString(parts.value(3), "yyyyMMddHH");
                when.setTimeZone(QTimeZone::utc());
                std::vector<std::string> models;
                for (const auto& m : parts.value(2).split(',', Qt::SkipEmptyParts)) {
                    models.push_back(m.toStdString());
                }
                const auto sources = WorldRender::loadSources(parts.value(1).toStdString(), models, when);
                for (const auto& s : sources) {
                    qWarning("seamcheck %-9s grid %dx%d step %.4f lon0 %.3f global %d", s.model.c_str(), s.grid.columns, s.grid.rows, s.grid.step, s.grid.lon0, s.grid.global() ? 1 : 0);
                    for (const double lat : {10.0, 40.0, -40.0}) {
                        double gapStart = -999.0;
                        for (double lon = -180.0; lon <= 180.001; lon += 0.05) {
                            float v = s.grid.sample(lon, lat);
                            if (std::isnan(v)) { v = s.grid.sample(lon + 360.0, lat); }
                            if (std::isnan(v)) { v = s.grid.sample(lon - 360.0, lat); }
                            if (std::isnan(v) && gapStart < -900.0) { gapStart = lon; }
                            if (!std::isnan(v) && gapStart > -900.0) { qWarning("   lat %5.1f no value from %.2f to %.2f", lat, gapStart, lon); gapStart = -999.0; }
                        }
                        if (gapStart > -900.0) { qWarning("   lat %5.1f no value from %.2f to the end", lat, gapStart); }
                    }
                }
                QTimer::singleShot(100, [] { QApplication::quit(); });
            } else if (route.startsWith("magcheck:")) {   // WXQT_OPEN=magcheck: the model guidance site's chart lists of the picture models against the charts the GRIB models draw (what is missing), then quits
                const struct { const char * picture; const std::vector<std::string> * ids; std::vector<const char *> grib; } lists[] = {
                    {"RAP", &UtilityModelNcepInterface::paramsRap, {"RRFS", "HRRR"}},
                    {"NAM", &UtilityModelNcepInterface::paramsNam, {"RRFS", "HRRR"}}, {"NAM-HIRES", &UtilityModelNcepInterface::paramsNamHires, {"RRFS", "HRRR"}},
                    {"HRW-ARW", &UtilityModelNcepInterface::paramsHrwNmm, {"RRFS", "HRRR"}}, {"HRW-ARW2", &UtilityModelNcepInterface::paramsHrwArw2, {"RRFS", "HRRR"}},
                    {"HRW-FV3", &UtilityModelNcepInterface::modelHrwFv3Params, {"RRFS", "HRRR"}}};
                for (const auto& list : lists) {
                    for (const auto * grib : list.grib) {
                        std::string missing;
                        int have = 0;
                        for (const auto& id : *list.ids) {
                            if (GfsChart::product(id, grib) != nullptr) { have++; } else { missing += " " + id; }
                        }
                        fprintf(stderr, "MAGCHECK %s vs %s: %d of %d drawn; missing:%s\n", list.picture, grib, have, static_cast<int>(list.ids->size()), missing.c_str());
                    }
                }
                if (qEnvironmentVariableIsSet("WXQT_HAZARD_TEST")) {   // WXQT_HAZARD_TEST=1: the hazard flow chart on made-up parameters (every outcome), printed
                    SoundingProfile profile;
                    profile.pres = {1000, 500};
                    profile.hght = {100, 5500};
                    profile.tmpc = {-3, -30};
                    profile.dwpc = {-5, -35};
                    profile.wdir = {270, 270};
                    profile.wspd = {40, 60};
                    profile.finalize();
                    const auto run = [&] (const char * name, const std::function<void(SoundingAnalysis&)>& set, double pwMean = -9999.0) {
                        SoundingAnalysis a;
                        a.effective.valid = true;
                        a.effective.botAgl = 0.0;
                        a.ml.valid = a.mu.valid = a.sb.valid = true;
                        a.ml.cin = a.mu.cin = -10.0;
                        a.sb.lclHght = 500.0;
                        a.ml.lclHght = 700.0;
                        set(a);
                        SoundingHazard::Input in;
                        in.pwMeanIn = pwMean;
                        in.pwSigmaIn = pwMean > 0 ? 0.2 : -9999.0;
                        fprintf(stderr, "HAZTEST %s -> %s\n", name, SoundingHazard::classify(profile, a, in).type.c_str());
                    };
                    run("pds", [] (SoundingAnalysis& a) { a.stpEffective = 4; a.stpFixed = 4; a.srh01 = 300; a.effectiveSrh = 300; a.kin46.stormRelative = {20, 0}; a.kin8.shear = {30, 20}; a.lowRh = a.midRh = 70; });
                    run("tor (stpE>=3)", [] (SoundingAnalysis& a) { a.stpEffective = 3.2; a.stpFixed = 1; a.srh01 = 100; });
                    run("tor (shear)", [] (SoundingAnalysis& a) { a.stpEffective = 1.2; a.kin46.stormRelative = {20, 0}; });
                    run("mrgl tor", [] (SoundingAnalysis& a) { a.stpEffective = 1.2; a.stpFixed = 0.3; });
                    run("mrgl tor 2", [] (SoundingAnalysis& a) { a.stpEffective = 1.2; a.effectiveSrh = 160; a.ml.cin = -140; });
                    run("svr", [] (SoundingAnalysis& a) { a.supercell = 5; });
                    run("mrgl svr", [] (SoundingAnalysis& a) { a.hail = 0.6; });
                    run("flash flood", [] (SoundingAnalysis& a) { a.precipitableWaterIn = 2.0; a.corfidi.upshear = {5, 5}; a.corfidi.downshear = {10, 10}; }, 1.0);
                    run("blizzard", [] (SoundingAnalysis& a) { a.precipitableWaterIn = 0.2; });
                    run("heat", [] (SoundingAnalysis& a) { a.surfaceRh = 60; });
                    run("none", [] (SoundingAnalysis&) {});
                }
                if (qEnvironmentVariableIsSet("WXQT_EXPORTDLG")) {   // WXQT_EXPORTDLG=<file>: the reusable export window with sample kinds and options, as a picture, then quits
                    const auto file = qEnvironmentVariable("WXQT_EXPORTDLG");
                    ExportDialog dialog{nullptr, "Export", "Save what is on the map. An area at full color applies to the picture of the view and to a model chart; the lighter ACIS map to the picture of the view."};
                    dialog.addKind("view", "The view as it is (PNG or PDF)", "");
                    dialog.addKind("world", "The whole world on a world map projection", "");
                    dialog.addKind("titled", "The model chart, titled (the Model Viewer's picture)", "");
                    dialog.addKind("loop", "The model chart as a loop of hours, titled", "");
                    dialog.selectKind("titled");
                    dialog.addOption("area", "Area at full color (the rest lighter)", {{"", "None (the whole picture at full color)"}, {"CWA:SGF", "Office SGF  Springfield, MO"}}, "CWA:SGF", {"view", "titled"});
                    dialog.addOption("fill", "Lighter ACIS map behind the whole picture", {{"", "No fill"}, {"avgt-dep", "Average temperature, departure from normal"}}, "", {"view"});
                    QTimer::singleShot(600, &dialog, [&dialog, file] { dialog.grab().save(file); dialog.reject(); });
                    dialog.exec();
                }
                if (qEnvironmentVariableIsSet("WXQT_MENU")) {   // WXQT_MENU=<file>: the one right-click save menu on a picture (and on a widget) as a picture, then quits
                    const auto file = qEnvironmentVariable("WXQT_MENU");
                    QImage sample{300, 200, QImage::Format_ARGB32};
                    sample.fill(QColor{80, 140, 200});
                    QByteArray bytes;
                    QBuffer buffer{&bytes};
                    buffer.open(QIODevice::WriteOnly);
                    sample.save(&buffer, "PNG");
                    QTimer::singleShot(600, [file] {
                        if (auto * popup = QApplication::activePopupWidget()) {
                            popup->grab().save(file);
                            popup->close();
                        }
                    });
                    QWidget anchor;
                    ChartExport::Capabilities caps;
                    caps.still = bytes;
                    caps.title = "sample picture";
                    caps.zoom = [] {};
                    caps.saveLoop = [] {};
                    anchor.show();
                    ChartExport::popupMenu(&anchor, QPoint{100, 100}, caps);
                }
                if (const auto spec = qEnvironmentVariable("WXQT_PANELS"); !spec.isEmpty()) {   // WXQT_PANELS=<model>:<chart>[:<member>],...  WXQT_DRAW_VALID=<yyyyMMddHH>  WXQT_DRAW_PNG=<file>  [WXQT_DRAW_COLUMNS=4] [WXQT_DRAW_WIDTH]: the charts of several models for one valid time, tiled
                    GfsRender::Session session;
                    std::vector<GfsRender::Panel> panels;
                    for (const auto& item : spec.split(',', Qt::SkipEmptyParts)) {
                        panels.push_back({item.section(':', 0, 0).toStdString(), item.section(':', 1, 1).toStdString(), item.section(':', 2, 2).toStdString()});
                    }
                    std::string error;
                    const auto bytes = GfsRender::sideBySide(session, panels, qEnvironmentVariable("WXQT_SECTOR", "CONUS").toStdString(), qEnvironmentVariable("WXQT_DRAW_VALID").toStdString(), qEnvironmentVariable("WXQT_DRAW_COLUMNS", "4").toInt(), qEnvironmentVariable("WXQT_DRAW_SCALE", "0.55").toDouble(), error);
                    if (const auto out = qEnvironmentVariable("WXQT_DRAW_PNG"); !out.isEmpty()) {
                        QFile file{out};
                        if (file.open(QIODevice::WriteOnly)) file.write(bytes);
                    }
                    fprintf(stderr, "MAGPANELS %s %s\n", bytes.isEmpty() ? "FAILED" : "ok", error.c_str());
                }
                if (const auto spec = qEnvironmentVariable("WXQT_DRAW"); !spec.isEmpty()) {   // WXQT_DRAW=<model>:<chart>:<hour>: draws that chart once and says how long it took
                    GfsRender::Session session;
                    std::string error;
                    QElapsedTimer timer;
                    timer.start();
                    GfsChart::Probe drawProbe;
                    const auto bytes = GfsRender::png(session, spec.section(':', 0, 0).toStdString(), spec.section(':', 1, 1).toStdString(), qEnvironmentVariable("WXQT_SECTOR", "CONUS").toStdString(), qEnvironmentVariable("WXQT_DRAW_RUN").toStdString(), spec.section(':', 2, 2).toInt(), [] { std::vector<std::string> ids; for (const auto& id : qEnvironmentVariable("WXQT_DRAW_OVERLAYS").split(',', Qt::SkipEmptyParts)) { ids.push_back(id.toStdString()); } return ids; }(), error, &drawProbe, [] { GfsRender::Variant v; v.standardDeviations = qEnvironmentVariableIsSet("WXQT_DRAW_SIGMA"); for (const auto& key : qEnvironmentVariable("WXQT_DRAW_HIDE").split(',', Qt::SkipEmptyParts)) { v.hideKeys.push_back(key.toStdString()); } v.scale = qEnvironmentVariableIntValue("WXQT_DRAW_WIDTH") / 1100.0; v.minutes = qEnvironmentVariableIntValue("WXQT_DRAW_MINUTES"); for (const auto& id : qEnvironmentVariable("WXQT_DRAW_VERSUS").split(',', Qt::SkipEmptyParts)) { v.overlayModels.push_back(id.toStdString()); } v.overlayKeepFill = qEnvironmentVariableIsSet("WXQT_DRAW_KEEPFILL"); return v; }());
                    if (const auto out = qEnvironmentVariable("WXQT_DRAW_PNG"); !out.isEmpty()) {   // WXQT_DRAW_PNG=<file> (WXQT_SECTOR=<area id>): the picture too
                        QFile file{out};
                        if (file.open(QIODevice::WriteOnly)) file.write(bytes);
                    }
                    if (const auto at = qEnvironmentVariable("WXQT_DRAW_HOVER"); !at.isEmpty()) {   // WXQT_DRAW_HOVER=<fx>,<fy> (fractions of the picture): the hover read-out there
                        fprintf(stderr, "HOVER %s\n", drawProbe.read(at.section(',', 0, 0).toDouble(), at.section(',', 1, 1).toDouble()).toStdString().c_str());
                    }
                    fprintf(stderr, "MAGDRAW %s %s in %.1f s %s\n", spec.toStdString().c_str(), bytes.isEmpty() ? "FAILED" : "ok", timer.elapsed() / 1000.0, error.c_str());
                }
                if (const auto spec = qEnvironmentVariable("WXQT_DRAW"); !spec.isEmpty() && qEnvironmentVariableIsSet("WXQT_DRAW_AT")) {   // with WXQT_DRAW_AT=<lat>,<lon>: the chart's fill and each set of lines at that point
                    GfsRender::Session session;
                    std::string error;
                    GfsGrid::Grid fill;
                    GfsChart::Ramp ramp;
                    GfsGrid::Grid windU, windV;
                    std::vector<GfsChart::ContourOut> contours;
                    GfsRender::Variant variant;
                    variant.fillOut = &fill;
                    variant.rampOut = &ramp;
                    variant.windUOut = &windU;
                    variant.windVOut = &windV;
                    variant.contoursOut = &contours;
                    for (const auto& key : qEnvironmentVariable("WXQT_DRAW_HIDE").split(',', Qt::SkipEmptyParts)) {   // WXQT_DRAW_HIDE=r9,r10: the layers left out
                        variant.hideKeys.push_back(key.toStdString());
                    }
                    GfsRender::png(session, spec.section(':', 0, 0).toStdString(), spec.section(':', 1, 1).toStdString(), qEnvironmentVariable("WXQT_SECTOR", "CONUS").toStdString(), qEnvironmentVariable("WXQT_DRAW_RUN").toStdString(), spec.section(':', 2, 2).toInt(), {}, error, nullptr, variant);
                    const auto at = qEnvironmentVariable("WXQT_DRAW_AT").split(',');
                    const double lat = at.value(0).toDouble(), lon = at.value(1).toDouble();
                    fprintf(stderr, "MAGAT fill %.2f\n", static_cast<double>(fill.sample(lon, lat)));
                    for (const auto& c : contours) {
                        fprintf(stderr, "MAGAT lines %s %.2f\n", c.set.title.c_str(), static_cast<double>(c.grid.sample(lon, lat)) * (c.set.scale == 0.0 ? 1.0 : c.set.scale));
                    }
                }
                if (const auto listed = qEnvironmentVariable("WXQT_LIST").toStdString(); !listed.empty()) {   // WXQT_LIST=<model>: the model's charts, id | label | picker group
                    for (const auto& product : GfsChart::products()) {
                        if (product.source == listed) {
                            fprintf(stderr, "MAGLIST %s | %s | %s\n", product.id.c_str(), product.label.c_str(), GfsChart::category(product).c_str());
                        }
                    }
                }
                if (const auto list = qEnvironmentVariable("WXQT_SOURCECHECK"); !list.isEmpty()) {   // WXQT_SOURCECHECK=<model,model>: Settings' source check of those models
                    GfsRender::Session session;
                    for (const auto& model : list.split(',')) {
                        const auto check = GfsRender::checkSource(session, model.toStdString());
                        fprintf(stderr, "%s: %s %s (%.1f s) %s\n", model.toStdString().c_str(), check.ok ? "OK" : (check.skipped ? "skipped" : "PROBLEM"), check.run.c_str(), check.seconds, check.detail.c_str());
                    }
                }
                if (const auto spec = qEnvironmentVariable("WXQT_AVAIL"); !spec.isEmpty()) {   // WXQT_AVAIL=<model>:<chart>: the hours of the newest run the chart can be drawn for (from the run's indexes)
                    const auto model = spec.section(':', 0, 0).toStdString(), chart = spec.section(':', 1, 1).toStdString();
                    std::string cycle, date;
                    const auto * def = GfsModels::find(model);
                    if (def != nullptr && GfsRender::latestCycle(model, cycle, "", &date)) {
                        std::vector<int> asked;
                        for (const auto& h : def->hours) {
                            for (int t = h.from; t <= h.to; t += std::max(h.step, 1)) {
                                asked.push_back(t);
                            }
                        }
                        GfsRender::Session session;
                        QElapsedTimer timer;
                        timer.start();
                        const auto found = GfsRender::availableHours(session, model, chart, date + cycle.substr(0, 2), asked);
                        std::string list;
                        for (const int h : found) { list += " " + std::to_string(h); }
                        fprintf(stderr, "MAGAVAIL %s %s %s%s: %d of %d hours in %.1f s:%s\n", model.c_str(), chart.c_str(), date.c_str(), cycle.c_str(), static_cast<int>(found.size()), static_cast<int>(asked.size()), timer.elapsed() / 1000.0, list.c_str());
                    }
                }
                if (const auto model = qEnvironmentVariable("WXQT_RENDER").toStdString(); !model.empty()) {   // WXQT_RENDER=<model>: draw every chart of that model once (hour 3, newest run) and say which could not be
                    GfsRender::Session session;
                    for (const auto& product : GfsChart::products()) {
                        if (model == "*" || product.source == model) {
                            std::string error;
                            int hour = qEnvironmentVariableIntValue("WXQT_HOUR") > 0 ? qEnvironmentVariableIntValue("WXQT_HOUR") : 3;   // (WXQT_HOUR=<n>: another hour)
                            if (model == "SPCREFS") {   // a field of SPC's store has its own hours (the 24 hour periods end at 00 and 12Z): the first one it has, as the screen's hour list offers
                                std::string cycle, date;
                                if (GfsRender::latestCycle(model, cycle, "", &date)) {
                                    const auto hours = SpcRefsLoader::fieldHours(GfsData::Run{date, cycle.substr(0, 2)}, [&product] { std::vector<std::string> v; for (const auto& w : product.wants) { v.push_back(w.variable); } return v; }());
                                    if (!hours.empty() && std::find(hours.begin(), hours.end(), hour) == hours.end()) {
                                        hour = hours.front();
                                    }
                                }
                            }
                            const auto bytes = GfsRender::png(session, model, product.id, "CONUS", "", hour, {}, error, nullptr);
                            fprintf(stderr, "MAGRENDER %s %s %s\n", product.id.c_str(), bytes.isEmpty() ? "FAILED" : "ok", error.c_str());
                        }
                    }
                }
                QTimer::singleShot(100, [] { QApplication::quit(); });
            } else if (route.startsWith("scalecheck:")) {   // WXQT_OPEN=scalecheck:<chart>:<model,model>:<yyyyMMddHH UTC>:<lat>,<lon>;<lat>,<lon>: each model's fill value at those places (a check of the units and scale factors), then quits
                const auto parts = route.split(':');
                auto when = QDateTime::fromString(parts.value(3), "yyyyMMddHH");
                when.setTimeZone(QTimeZone::utc());
                std::vector<std::string> models;
                for (const auto& m : parts.value(2).split(',', Qt::SkipEmptyParts)) {
                    models.push_back(m.toStdString());
                }
                const auto sources = WorldRender::loadSources(parts.value(1).toStdString(), models, when);
                for (const auto& place : parts.value(4).split(';', Qt::SkipEmptyParts)) {
                    const auto ll = place.split(',');
                    const double lat = ll.value(0).toDouble(), lon = ll.value(1).toDouble();
                    for (const auto& s : sources) {
                        float v = s.grid.sample(lon, lat);
                        if (std::isnan(v)) {
                            v = s.grid.sample(lon + 360.0, lat);
                        }
                        qWarning("scalecheck %6.2f %7.2f  %-9s %s F%-3d  fill %s  grid %dx%d step %.4f", lat, lon, s.model.c_str(), s.run.c_str(), s.hour, std::isnan(v) ? "--" : QString::number(v, 'f', 2).toUtf8().constData(), s.grid.columns, s.grid.rows, s.grid.step);
                    }
                }
                QTimer::singleShot(100, &a, &QCoreApplication::quit);
            } else if (route.startsWith("history:")) {   // WXQT_OPEN=history:<model>:<chart>:<yyyyMMddHH from>:<yyyyMMddHH to>:<step hours>:<out folder>[:north|south|equal]: the master map's history of initial states, each picture to a file (WXQT_WORLD_WIDTH; WXQT_HISTORY_STRIP=1 adds the vortex strip), then quits
                const auto parts = route.split(':');
                auto first = QDateTime::fromString(parts.value(3), "yyyyMMddHH");
                first.setTimeZone(QTimeZone::utc());
                auto * map = MasterMapViewer::openModels(&w, parts.value(1).toStdString(), parts.value(2).toStdString(), "", first);
                const QString folder = parts.value(6);
                const auto kind = parts.value(7);
                const auto projection = kind == "south" ? GlobeMapView::Projection::PolarSouth : kind == "equal" ? GlobeMapView::Projection::EqualEarth : GlobeMapView::Projection::PolarNorth;
                if (GlobeMapView::isPolar(projection)) {
                    GlobeMapView::setPolarFrame(qEnvironmentVariableIntValue("WXQT_POLAR_REACH") > 0 ? qEnvironmentVariableIntValue("WXQT_POLAR_REACH") : 30, false);
                }
                QTimer::singleShot(8000, map, [map, parts, folder, projection] {
                    auto from = QDateTime::fromString(parts.value(3), "yyyyMMddHH"), to = QDateTime::fromString(parts.value(4), "yyyyMMddHH");
                    from.setTimeZone(QTimeZone::utc());
                    to.setTimeZone(QTimeZone::utc());
                    std::vector<QDateTime> when;
                    for (auto t = from; t <= to; t = t.addSecs(3600LL * std::max(1, parts.value(5).toInt()))) {
                        when.push_back(t);
                    }
                    std::vector<QByteArray> frames;
                    std::vector<QString> skipped;
                    QDir{}.mkpath(folder);
                    map->initialStateFrames(when, projection, qEnvironmentVariableIntValue("WXQT_WORLD_WIDTH") > 0 ? qEnvironmentVariableIntValue("WXQT_WORLD_WIDTH") : 800, frames, skipped, [&when] (size_t i) { qWarning("history: frame %zu of %zu (%s)", i + 1, when.size(), when[i].toString("yyyy-MM-dd HH").toUtf8().constData()); return true; }, qEnvironmentVariableIsSet("WXQT_HISTORY_STRIP"), [] { auto t = QDateTime::fromString(qEnvironmentVariable("WXQT_HISTORY_CHANGE"), "yyyyMMddHH"); if (t.isValid()) { t.setTimeZone(QTimeZone::utc()); } return t; }());
                    for (size_t i = 0; i < frames.size(); i++) {
                        QFile out{folder + QString{"/frame%1.png"}.arg(i, 3, 10, QChar{'0'})};
                        if (out.open(QIODevice::WriteOnly)) {
                            out.write(frames[i]);
                        }
                    }
                    qWarning("history: %zu pictures, %zu skipped", frames.size(), skipped.size());
                    QTimer::singleShot(500, qApp, &QCoreApplication::quit);
                });
            } else if (route.startsWith("section:")) {   // WXQT_OPEN=section:<model>:<yyyyMMddHH from>:<yyyyMMddHH to>:<step hours>:<out.png>[:north|south][:levels 10,30,50,...]: the vortex section (the 60 degree zonal-mean wind, a row for each level), then quits
                const auto parts = route.split(':');
                auto from = QDateTime::fromString(parts.value(2), "yyyyMMddHH"), to = QDateTime::fromString(parts.value(3), "yyyyMMddHH");
                from.setTimeZone(QTimeZone::utc());
                to.setTimeZone(QTimeZone::utc());
                std::vector<QDateTime> when;
                for (auto t = from; t <= to; t = t.addSecs(3600LL * std::max(1, parts.value(4).toInt()))) {
                    when.push_back(t);
                }
                std::vector<int> levels;
                for (const auto& l : (parts.value(7).isEmpty() ? QString{"10,30,50,100,500,850"} : parts.value(7)).split(',')) {
                    levels.push_back(l.toInt());
                }
                const bool south = parts.value(6) == "south";
                const auto model = parts.value(1).toStdString();
                const QString out = parts.value(5);
                const int latitudesOf = parts.value(7).startsWith("lat") ? parts.value(7).mid(3).toInt() : 0;   // (":lat10": the time-latitude section of 10 mb)
                QTimer::singleShot(500, &a, [when, levels, south, model, out, latitudesOf, &a] {
                    VortexSection::Series series;
                    const auto progress = [] (size_t i, size_t n) { qWarning("section: time %zu of %zu", i + 1, n); return true; };
                    const bool ok = latitudesOf > 0 ? VortexSection::collectLatitudes(model, when, latitudesOf, south, series, progress) : VortexSection::collect(model, when, levels, south, series, progress);
                    if (qEnvironmentVariable("WXQT_SECTION_SCALE") == "global") {   // WXQT_SECTION_SCALE=global: one scale for every row (the default is each row by its own)
                        series.perRow = false;
                    }
                    const auto image = ok ? VortexSection::draw(series, 1400, QString::fromStdString(model) + " initial states, " + when.front().toString("yyyy-MM-dd") + " to " + when.back().toString("yyyy-MM-dd")) : QImage{};
                    qWarning("section: %s (%zu levels)", image.isNull() ? "no picture" : "saved", series.levels.size());
                    if (!image.isNull()) {
                        image.save(out, "PNG");
                    }
                    QTimer::singleShot(200, &a, &QCoreApplication::quit);
                });
            } else if (route.startsWith("waves:")) {   // WXQT_OPEN=waves:<model>:<yyyyMMddHH from>:<yyyyMMddHH to>:<step hours>:<out.png>[:north|south][:level, 10]: wave 1 and 2 of the height at 60 degrees, and the zonal-mean wind, through the dates, then quits
                const auto parts = route.split(':');
                auto from = QDateTime::fromString(parts.value(2), "yyyyMMddHH"), to = QDateTime::fromString(parts.value(3), "yyyyMMddHH");
                from.setTimeZone(QTimeZone::utc());
                to.setTimeZone(QTimeZone::utc());
                std::vector<QDateTime> when;
                for (auto t = from; t <= to; t = t.addSecs(3600LL * std::max(1, parts.value(4).toInt()))) {
                    when.push_back(t);
                }
                const int level = parts.value(7).isEmpty() ? 10 : parts.value(7).toInt();
                const bool south = parts.value(6) == "south";
                const auto model = parts.value(1).toStdString();
                const QString out = parts.value(5);
                QTimer::singleShot(500, &a, [when, level, south, model, out, &a] {
                    VortexSection::Waves waves;
                    const bool ok = VortexSection::collectWaves(model, when, level, south, waves, [] (size_t i, size_t n) { qWarning("waves: time %zu of %zu", i + 1, n); return true; });
                    const auto image = ok ? VortexSection::drawWaves(waves, 1400, QString::fromStdString(model) + " initial states, " + when.front().toString("yyyy-MM-dd") + " to " + when.back().toString("yyyy-MM-dd")) : QImage{};
                    qWarning("waves: %s", image.isNull() ? "no picture" : "saved");
                    for (size_t i = 0; i < waves.when.size(); i += std::max<size_t>(1, waves.when.size() / 8)) {
                        qWarning("waves: %s wave1 %.1f wave2 %.1f wind %.1f", waves.when[i].toString("MM-dd HH").toUtf8().constData(), waves.wave1[i], waves.wave2[i], waves.wind[i]);
                    }
                    if (!image.isNull()) {
                        image.save(out, "PNG");
                    }
                    QTimer::singleShot(200, &a, &QCoreApplication::quit);
                });
            } else if (route.startsWith("looprange:")) {   // WXQT_OPEN=looprange:<yyyyMMddHHmm from>:<yyyyMMddHHmm to>:<layer id>: the master map looping between the two times
                const auto parts = route.split(':');
                auto * map = new MasterMapViewer{&w};
                auto from = QDateTime::fromString(parts.value(1), "yyyyMMddHHmm"), to = QDateTime::fromString(parts.value(2), "yyyyMMddHHmm");
                from.setTimeZone(QTimeZone::utc());
                to.setTimeZone(QTimeZone::utc());
                map->openAt(to, 36.0, -97.0, 900, {parts.value(3).toStdString()});
                map->applyRange(from, to);
            } else if (route.startsWith("mcoptions:")) {   // WXQT_OPEN=mcoptions:<out.png>: the model chart layer's option controls on their own, with the chart picker opened
                auto * layer = new ModelChartLayer;
                auto * options = layer->options(nullptr, [] {});
                options->setMinimumWidth(320);
                options->show();
                options->findChildren<QPushButton *>().at(1)->click();
                const QString out = route.mid(10);
                QTimer::singleShot(2000, options, [options, out] {
                    options->grab().save(out);
                    for (auto * dialog : QApplication::topLevelWidgets()) {
                        if (dialog != options && dialog->isVisible()) {
                            dialog->grab().save(out + ".picker.png");
                        }
                    }
                });
            } else if (route == "network") {   // WXQT_OPEN=network: the list of what the network client has queued and in flight
                NetStatus::show(&w);
            } else if (route == "cache") {   // WXQT_OPEN=cache: the summary of what is kept on disk
                new CacheSummaryViewer{&w};
            } else if (route.startsWith("master:")) {   // WXQT_OPEN=master:<the start of a view's name>: the master map on that view (the preset the box lists)
                new MasterMapViewer{&w, route.mid(7).toStdString()};
            } else if (route.startsWith("bufkit:")) {   // WXQT_OPEN=bufkit:KSGF[:RRFS[:yyyyMMddHHmm UTC]]: a BUFKIT model sounding of that station (at that valid time)
                const auto parts = route.split(':');
                const auto when = QDateTime::fromString(parts.value(3), "yyyyMMddHHmm");
                new SoundingViewer{&w, parts.value(2, "RRFS").toStdString(), parts.value(1).toStdString(), when.isValid() ? QDateTime{when.date(), when.time(), QTimeZone::utc()} : QDateTime{}};
            } else if (route.startsWith("bufkitruns:")) {   // WXQT_OPEN=bufkitruns:KSGF:RRFS:yyyyMMddHHmm (UTC): the run-to-run window of that station and valid time
                const auto parts = route.split(':');
                auto when = QDateTime::fromString(parts.value(3), "yyyyMMddHHmm");
                when.setTimeZone(QTimeZone::utc());
                auto * runsViewer = new BufkitRunsViewer{&w, parts.value(2, "RRFS").toStdString(), parts.value(1).toStdString(), when};
                if (parts.value(4) == "nbm") {   // WXQT_OPEN=bufkitruns:KSGF:RRFS:202612230000:nbm
                    runsViewer->useBlend();
                }
                if (!parts.value(5).isEmpty()) {   // ...:<source, bufkit or nbm>:<n>: the n-th field of its list
                    runsViewer->showNumber(parts.value(5).toInt());
                }
            } else if (route.startsWith("recon:")) {   // WXQT_OPEN=recon:<NHC id>:<name>, e.g. recon:al092026:Isaias: the one-flight recon page
                const auto parts = route.split(':');
                new ReconViewer{&w, parts.value(1).toStdString(), parts.value(2).toStdString()};
            } else if (route.startsWith("season:")) {   // WXQT_OPEN=season:al (or ep): the seasons screen, loaded here (it blocks until the data is read)
                auto seasons = std::make_shared<HurricaneData::SeasonData>();
                HurricaneData::loadSeason(*seasons, route.section(':', 1, 1).toStdString());
                new SeasonViewer{&w, seasons};
            } else if (route.startsWith("homeshot:")) {   // WXQT_OPEN=homeshot:<width>:<height>:<out.png>: the home screen at that size, saved after WXQT_WAIT seconds (default 30)
                const auto parts = route.split(':');
                w.resize(parts.value(1).toInt(), parts.value(2).toInt());
                QTimer::singleShot(std::max(10, qEnvironmentVariableIntValue("WXQT_WAIT") > 0 ? qEnvironmentVariableIntValue("WXQT_WAIT") : 30) * 1000, &w, [&w, file = parts.value(3)] {
                    w.grab().save(file);
                    std::_Exit(0);
                });
            } else if (route.startsWith("thumb:")) {   // WXQT_OPEN=thumb:<home thumbnail token>:<out file>: what that home tile would show
                const auto bytes = HomeThumbnails::fetch(route.section(':', 1, 1).toStdString());
                QFile out{route.section(':', 2, 2)};
                if (out.open(QIODevice::WriteOnly)) out.write(bytes);
                fprintf(stderr, "thumb: %lld bytes\n", static_cast<long long>(bytes.size()));
                std::_Exit(0);
            } else if (route == "hdf5extract") {   // WXQT_OPEN=hdf5extract WXQT_HDF5_SRC=<file or url> WXQT_HDF5_VAR=<variable> WXQT_HDF5_OUT=<out.nc>: a variable of a NetCDF-4 file read by ranges and written as a small classic NetCDF file
                const auto source = qEnvironmentVariable("WXQT_HDF5_SRC");
                auto fetched = std::make_shared<long long>(0);
                const Hdf5Range::Fetch fetch = [source, fetched] (long long start, long long end) {
                    QByteArray bytes;
                    if (source.startsWith("/")) {
                        QFile f{source};
                        if (f.open(QIODevice::ReadOnly) && f.seek(start)) {
                            bytes = f.read(end - start + 1);
                        }
                    } else {
                        bytes = URL::getBytesRangeManaged(source.toStdString(), start, end);
                    }
                    *fetched += bytes.size();
                    return bytes;
                };
                std::string error;
                const bool ok = Hdf5Range::extract(fetch, qEnvironmentVariable("WXQT_HDF5_VAR").toStdString(), qEnvironmentVariable("WXQT_HDF5_OUT"), error, qEnvironmentVariable("WXQT_HDF5_CACHE"));
                fprintf(stderr, "hdf5extract: %s %s (%lld bytes read)\n", ok ? "ok" : "failed", error.c_str(), *fetched);
                std::_Exit(ok ? 0 : 1);
            } else if (route.startsWith("chartpng:")) {   // WXQT_OPEN=chartpng:<model>:<chart>:<forecast hour>:<area id>:<out file>[:<run yyyyMMddHH>]: the model screen's chart of the newest run (or that one) drawn to a file (640 wide, as a tile)
                const auto parts = route.split(':');
                GfsRender::Session session;
                std::string error;
                GfsRender::Variant variant;
                variant.width = qEnvironmentVariableIntValue("WXQT_WIDTH") > 0 ? qEnvironmentVariableIntValue("WXQT_WIDTH") : 640;   // WXQT_WIDTH=<pixels>
                std::vector<std::string> ticked;   // WXQT_OVERLAYS=<id,id ...>: the lines and barbs ticked onto the chart (barbs_850,barbs_700,barbs_500 for the stacked winds)
                for (const auto& id : qEnvironmentVariable("WXQT_OVERLAYS").split(',', Qt::SkipEmptyParts)) {
                    ticked.push_back(id.toStdString());
                }
                if (const auto cross = qEnvironmentVariable("WXQT_CROSS"); cross.contains(':')) {   // WXQT_CROSS=<model>:<chart id>: another model's chart laid over this one as a translucent fill (section 10 of the plan)
                    variant.crossModel = cross.section(':', 0, 0).toStdString();
                    variant.crossChart = cross.section(':', 1).toStdString();
                    variant.fadeFill = qEnvironmentVariableIsSet("WXQT_CROSS_FADE");   // WXQT_CROSS_FADE=1: the chart's own fill pale
                }
                for (const auto& id : qEnvironmentVariable("WXQT_VERSUS").split(',', Qt::SkipEmptyParts)) {   // WXQT_VERSUS=<model,model>: those models' lines drawn over this one's (the Overlay models... of the screen)
                    variant.overlayModels.push_back(id.toStdString());
                }
                GfsChart::Probe probe;
                const auto bytes = GfsRender::png(session, parts.value(1).toStdString(), parts.value(2).toStdString(), parts.value(4).toStdString(), parts.value(6).toStdString(), parts.value(3).toInt(), ticked, error, &probe, variant);
                if (const auto hover = qEnvironmentVariable("WXQT_HOVER"); !hover.isEmpty()) {   // WXQT_HOVER=<fx>,<fy> (0 to 1 of the picture): the hover read-out at that point, to stderr
                    fprintf(stderr, "HOVER %s\n", probe.read(hover.section(',', 0, 0).toDouble(), hover.section(',', 1, 1).toDouble()).replace('\n', " | ").toStdString().c_str());
                }
                if ((parts.value(2) == "nice_weather" || parts.value(2) == "nice_gross_weather") && probe.valid()) {   // the area at each level, as the nice weather page counts it
                    fprintf(stderr, "%s\n", NiceWeatherOutlook::summaryOf(probe.fields.front().grid).c_str());
                }
                if (const auto samples = qEnvironmentVariable("WXQT_SAMPLES"); !samples.isEmpty() && probe.valid()) {   // WXQT_SAMPLES=<in.csv>,<out.csv>: the chart's value at each "lat,lon" line (the fill grid at those places)
                    QFile in{samples.section(',', 0, 0)}, result{samples.section(',', 1, 1)};
                    if (in.open(QIODevice::ReadOnly) && result.open(QIODevice::WriteOnly)) {
                        const auto nearest = [] (const GfsGrid::Grid& g, double lon, double lat) {   // the value of the cell the place is in (a level is a class, not a number to blend; and a coastal place keeps its cell)
                            if (g.empty()) {
                                return std::numeric_limits<float>::quiet_NaN();
                            }
                            const int row = static_cast<int>(std::lround((g.lat0 - lat) / g.step));
                            double x = lon;
                            while (x < g.lon0) {
                                x += 360.0;
                            }
                            int column = static_cast<int>(std::lround((x - g.lon0) / g.step));
                            if (g.global()) {
                                column %= g.columns;
                            }
                            return row < 0 || row >= g.rows || column < 0 || column >= g.columns ? std::numeric_limits<float>::quiet_NaN() : g.at(column, row);
                        };
                        while (!in.atEnd()) {
                            const auto cells = in.readLine().trimmed().split(',');
                            if (cells.size() >= 2) {
                                QByteArray line;
                                for (size_t k = 0; k < probe.fields.size(); k++) {   // the fill, then every other grid of the chart (the hover's values), in order, each at the nearest cell
                                    line += (k == 0 ? "" : ",") + QByteArray::number(nearest(probe.fields[k].grid, cells[1].toDouble(), cells[0].toDouble()), 'f', 3);
                                }
                                result.write(line + "\n");
                            }
                        }
                    }
                }
                QFile out{parts.value(5)};
                if (out.open(QIODevice::WriteOnly)) out.write(bytes);
                fprintf(stderr, "chartpng: %lld bytes %s\n", static_cast<long long>(bytes.size()), error.c_str());
                std::_Exit(0);
            } else if (route.startsWith("sar:")) {   // WXQT_OPEN=sar:<NHC id>:<name>:<year>, e.g. sar:ep202026:Simon:2026: NOAA STAR's SAR winds of the storm
                new SarWindsViewer{&w, route.section(':', 1, 1).toStdString(), route.section(':', 2, 2).toStdString(), route.section(':', 3, 3).toInt()};
            } else if (route == "drought") {   // WXQT_OPEN=drought: the drought dashboard (WXQT_TAB=<n> for its other tabs)
                auto * viewer = new DroughtViewer{&w};
                if (const auto file = qEnvironmentVariable("WXQT_GRAB"); !file.isEmpty()) {   // WXQT_GRAB=<out.png> [WXQT_WAIT=<s>]: the window saved after a while (WXQT_COMPARE=<n>, WXQT_AREA=<id> choose what it shows)
                    QTimer::singleShot(std::max(10, qEnvironmentVariableIntValue("WXQT_WAIT")) * 1000, viewer, [viewer, file] {
                        viewer->grab().save(file);
                        std::_Exit(0);
                    });
                }
            } else if (route.startsWith("placesearch:")) {   // WXQT_OPEN=placesearch:<text>: the online place search's matches (Wikipedia and OpenStreetMap), to stderr, then quit
                const auto found = PlaceSearch::search(route.mid(12).toStdString());
                for (const auto& hit : found.hits) {
                    fprintf(stderr, "%s | %s | %.4f,%.4f | %s\n", hit.name.c_str(), hit.detail.c_str(), hit.lat, hit.lon, hit.source.c_str());
                }
                for (const auto& service : found.failed) {
                    fprintf(stderr, "could not reach %s\n", service.c_str());
                }
                std::_Exit(0);
            } else if (route.startsWith("fetchtest:")) {   // WXQT_OPEN=fetchtest:<url>: two requests for the url at once through the network client, with what it did (retries, sharing), then quit
                const auto url = route.mid(10).toStdString();
                QElapsedTimer timer;
                timer.start();
                auto first = std::async(std::launch::async, [&url] { return URL::getBytesWithStatus(url, *new int); });
                auto second = std::async(std::launch::async, [&url] { return URL::getBytesWithStatus(url, *new int); });
                const auto a = first.get(), b = second.get();
                const auto t = NetManager::totals();
                fprintf(stderr, "fetchtest: %lld and %lld bytes in %.2f s, finished %lld, shared %lld, retried %lld\n", static_cast<long long>(a.size()), static_cast<long long>(b.size()), timer.elapsed() / 1000.0,
                        t.requests, t.reused, t.retried);
                std::_Exit(0);
            } else if (route.startsWith("variant:")) {   // WXQT_OPEN=variant:<model>:<chart>:<area>:<hour>:<change|max>:<hours back | number of hours>:<out.png>: a change / maximum chart written to a file, then quit
                const auto parts = route.split(':');
                if (parts.size() >= 8) {
                    GfsRender::Session session;
                    GfsRender::Variant variant;
                    variant.member = qEnvironmentVariable("WXQT_MEMBER").toStdString();   // WXQT_MEMBER=p05 / m002: one member of an ensemble's chart
                    const int hour = parts[4].toInt(), n = parts[6].toInt();
                    if (parts[5] == "plain") {
                        variant.kind = GfsRender::Variant::Kind::None;
                    } else if (parts[5] == "change") {
                        variant.kind = GfsRender::Variant::Kind::Change;
                        variant.hoursBack = n;
                    } else {
                        variant.kind = GfsRender::Variant::Kind::Max;
                        for (int h = hour - n; h <= hour; h += 3) variant.hours.push_back(h);
                    }
                    std::string error;
                    QElapsedTimer timer;
                    timer.start();
                    auto bytes = GfsRender::png(session, parts[1].toStdString(), parts[2].toStdString(), parts[3].toStdString(), "", hour, {}, error, nullptr, variant);
                    // a chart that waits for something worked out in the background (the standard deviations): ask again every 20 s, up to WXQT_WAIT minutes
                    for (int waited = 0; bytes.isEmpty() && error.find("worked out") != std::string::npos && waited < qEnvironmentVariableIntValue("WXQT_WAIT") * 3; waited++) {
                        fprintf(stderr, "variant: %s\n", error.c_str());
                        QThread::sleep(20);
                        error.clear();
                        bytes = GfsRender::png(session, parts[1].toStdString(), parts[2].toStdString(), parts[3].toStdString(), "", hour, {}, error, nullptr, variant);
                    }
                    QFile out{parts[7]};
                    if (out.open(QIODevice::WriteOnly)) out.write(bytes);
                    fprintf(stderr, "variant: %lld bytes %.2f s, %.2f MB received %s\n", static_cast<long long>(bytes.size()), timer.elapsed() / 1000.0, NetManager::totals().bytes / 1048576.0, error.c_str());
                }
                std::_Exit(0);
            } else if (route.startsWith("cfsprobe:")) {   // WXQT_OPEN=cfsprobe:<variable key>:<month yyyymm>:<lat>:<lon>: prints the CFS run's field values (no window), then quits
                const auto parts = route.split(':');
                const auto * variable = UtilityCfs::find(parts.value(1, "t2m").toStdString());
                UtilityCfs::Run run;
                std::string error;
                GfsGrid::Grid grid;
                if (variable == nullptr || !UtilityCfs::latestRun(run)) {
                    qWarning("cfsprobe: no run (%s)", variable == nullptr ? "unknown variable" : "none found");
                } else {
                    qWarning("cfsprobe: newest run %s", UtilityCfs::runText(run).c_str());
                    const auto months = UtilityCfs::months(run);
                    const auto month = parts.value(2).isEmpty() ? months[1] : parts.value(2).toStdString();
                    const double lat = parts.value(3, "39.1").toDouble(), lon = parts.value(4, "-94.6").toDouble();
                    for (int member = 1; member <= 2; member++) {
                        if (UtilityCfs::monthly(run, member, *variable, month, grid, error)) {
                            qWarning("cfsprobe: member %d %s monthly mean %s: grid %dx%d, value at %.1f,%.1f = %.2f %s", member, variable->key.c_str(), month.c_str(), grid.columns, grid.rows, lat, lon,
                                     grid.sample(lon < 0 ? lon + 360.0 : lon, lat), variable->units.c_str());
                        } else {
                            qWarning("cfsprobe: member %d monthly %s: %s", member, month.c_str(), error.c_str());
                        }
                    }
                    for (const bool deviations : {false, true}) {
                        if (UtilityCfs::monthlyDeparture(run, 1, *variable, month, deviations, 1999, grid, error)) {
                            qWarning("cfsprobe: member 1 %s %s departure from the 1999-2010 normal at %.1f,%.1f = %.2f %s", variable->key.c_str(), month.c_str(), lat, lon, grid.sample(lon < 0 ? lon + 360.0 : lon, lat), deviations ? "standard deviations" : variable->units.c_str());
                        } else {
                            qWarning("cfsprobe: departure (%s): %s", deviations ? "deviations" : "units", error.c_str());
                        }
                    }
                    for (const int hour : {6}) {
                        if (UtilityCfs::daily(run, 1, *variable, hour, grid, error)) {
                            qWarning("cfsprobe: member 1 %s f%d: grid %dx%d lon0 %.1f lat0 %.1f, value at %.1f,%.1f = %.2f %s", variable->key.c_str(), hour, grid.columns, grid.rows, grid.lon0, grid.lat0, lat, lon,
                                     grid.sample(lon < 0 ? lon + 360.0 : lon, lat), variable->units.c_str());
                        } else {
                            qWarning("cfsprobe: f%d: %s", hour, error.c_str());
                        }
                    }
                }
                QTimer::singleShot(100, [] { QApplication::quit(); });
            } else if (route.startsWith("cropdrought:")) {   // WXQT_OPEN=cropdrought:<commodity>:<yyyymmdd of a Tuesday>: the share of the commodity in each drought category (DroughtCrops), to stderr; the census table is fetched with WXQT_NASS_KEY
                const auto parts = route.mid(12).split(':');
                std::string error;
                const auto * commodity = DroughtCrops::find(parts.value(0).toStdString());
                const auto week = QDate::fromString(parts.value(1), "yyyyMMdd");
                DroughtCrops::WeekCounties grid;
                if (commodity == nullptr || !week.isValid()) {
                    qWarning("cropdrought: use cropdrought:<commodity>:<yyyymmdd>");
                } else if (!DroughtCrops::weekCounties(week, grid, error)) {
                    qWarning("cropdrought: %s", error.c_str());
                } else {
                    const int census = DroughtCrops::censusFor(week);
                    const auto table = DroughtCrops::table(*commodity, census, error);
                    if (table.empty()) {
                        qWarning("cropdrought: %s", error.c_str());
                    } else {
                        const auto share = DroughtCrops::share(grid, table);
                        qWarning("cropdrought: %s %s, the %d census, %d counties (%.4g %s): D0 or worse %.1f, D1 %.1f, D2 %.1f, D3 %.1f, D4 %.1f percent", commodity->name.c_str(),
                                 week.toString("yyyy-MM-dd").toUtf8().constData(), census, share.counties, share.total, commodity->unit.c_str(), share.atLeast[0], share.atLeast[1], share.atLeast[2],
                                 share.atLeast[3], share.atLeast[4]);
                    }
                }
                QTimer::singleShot(100, [] { QApplication::quit(); });
            } else if (route.startsWith("cropseed:")) {   // WXQT_OPEN=cropseed:<commodity>:<census>:<a Quick Stats JSON file>: the table kept in the drought cache from an answer already had (no request)
                const auto parts = route.mid(9).split(':');
                QFile file{parts.value(2)};
                std::string error;
                const auto * commodity = DroughtCrops::find(parts.value(0).toStdString());
                if (commodity != nullptr && file.open(QIODevice::ReadOnly)) {
                    const auto csv = DroughtCrops::parseQuickStats(file.readAll().toStdString(), error);
                    qWarning("cropseed: %s", csv.empty() ? error.c_str() : (std::to_string(std::count(csv.begin(), csv.end(), '\n')) + " counties kept").c_str());
                    if (!csv.empty()) {
                        PermanentCache{"drought"}.write("crops/" + commodity->key + "_" + parts.value(1).toStdString() + ".csv", csv);
                    }
                }
                QTimer::singleShot(100, [] { QApplication::quit(); });
            } else if (route.startsWith("gribscan:")) {   // WXQT_OPEN=gribscan:<url of a GRIB2 file>: the index made from the heads of its messages (GribScanIndex), to stderr
                QByteArray text;
                if (route.mid(9).startsWith('/')) {   // (a file on this computer: its messages are read in memory)
                    QFile file{route.mid(9)};
                    if (file.open(QIODevice::ReadOnly)) {
                        text = QByteArray::fromStdString(GribScanIndex::scan(file.readAll()));
                    }
                } else {
                    text = GribScanIndex::index(route.mid(9).toStdString() + GribScanIndex::suffix);
                }
                std::fwrite(text.constData(), 1, static_cast<size_t>(text.size()), stderr);
                std::_Exit(text.isEmpty() ? 1 : 0);
            } else if (route.startsWith("cfsscan:")) {   // WXQT_OPEN=cfsscan:<a GRIB2 file>: the index lines made from its messages (a check of CfsArchiveIndex::scan)
                QFile file{route.mid(8)};
                if (file.open(QIODevice::ReadOnly)) {
                    const auto text = CfsArchiveIndex::scan(file.readAll());
                    qWarning("cfsscan: %zu lines", static_cast<size_t>(std::count(text.begin(), text.end(), '\n')));
                    int shown = 0;
                    for (const auto& line : QString::fromStdString(text).split('\n')) {
                        if (shown++ < 400 && (line.contains(":HGT:500 mb") || line.contains(":TMP:850 mb") || line.contains("PRMSL") || line.contains(":UGRD:500") || line.contains(":VGRD:500") || shown < 4)) {
                            qWarning("cfsscan: %s", qPrintable(line));
                        }
                    }
                }
                QTimer::singleShot(100, [] { QApplication::quit(); });
            } else if (route.startsWith("cfsinterp:")) {   // WXQT_OPEN=cfsinterp:<variable key>:<lead month>: the blended normal of a start date (from the 1st and 16th) against the file of that date
                const auto parts = route.split(':');
                const auto * variable = UtilityCfs::find(parts.value(1, "t2m").toStdString());
                const int lead = parts.value(2, "1").toInt();
                if (variable != nullptr) {
                    for (const int month : {1, 4, 7, 10}) {
                        for (const int day : {6, 11, 21, 26}) {
                            const QDate d{2025, month, day};
                            GfsGrid::Grid truth, blended;
                            std::string error;
                            const auto name = d.toString("yyyyMMdd").toStdString();
                            if (!UtilityCfs::climatologyOn(*variable, name, lead, false, 1999, truth, error) || !UtilityCfs::climatology(*variable, {name, "00"}, lead, false, 1999, blended, error)) {
                                qWarning("cfsinterp: %s: %s", qPrintable(d.toString()), error.c_str());
                                continue;
                            }
                            double square = 0.0, usSquare = 0.0, biggest = 0.0;
                            size_t n = 0, usN = 0;
                            for (int r = 0; r < truth.rows; r++) {
                                for (int c = 0; c < truth.columns; c++) {
                                    const size_t i = static_cast<size_t>(r) * static_cast<size_t>(truth.columns) + static_cast<size_t>(c);
                                    const double e = blended.values[i] - truth.values[i];
                                    if (std::isnan(e)) {
                                        continue;
                                    }
                                    square += e * e;
                                    biggest = std::max(biggest, std::abs(e));
                                    n++;
                                    const double lat = truth.lat0 - r * truth.step, lon = truth.lon0 + c * truth.step;
                                    if (lat > 24.0 && lat < 50.0 && ((lon > -125.0 && lon < -66.0) || (lon > 235.0 && lon < 294.0))) {
                                        usSquare += e * e;
                                        usN++;
                                    }
                                }
                            }
                            if (day == 26) {   // the size of the field and of its spread, to read the error against
                                GfsGrid::Grid spread;
                                if (UtilityCfs::climatologyOn(*variable, name, lead, true, 1999, spread, error)) {
                                    double mean = 0.0, spreadMean = 0.0;
                                    size_t k = 0;
                                    for (size_t i = 0; i < truth.values.size(); i++) {
                                        if (!std::isnan(truth.values[i]) && !std::isnan(spread.values[i])) {
                                            mean += std::abs(truth.values[i]);
                                            spreadMean += spread.values[i];
                                            k++;
                                        }
                                    }
                                    qWarning("cfsinterp: %s %s: the normal averages %.2f in size, its year-to-year spread %.2f %s", variable->key.c_str(), qPrintable(d.toString("MM-dd")), mean / static_cast<double>(k), spreadMean / static_cast<double>(k), variable->units.c_str());
                                }
                            }
                            qWarning("cfsinterp: %s lead %d %s: rms %.3f (US %.3f), largest %.2f %s", variable->key.c_str(), lead, qPrintable(d.toString("MM-dd")), std::sqrt(square / static_cast<double>(n)),
                                     std::sqrt(usSquare / static_cast<double>(std::max<size_t>(1, usN))), biggest, variable->units.c_str());
                        }
                    }
                }
                QTimer::singleShot(100, [] { QApplication::quit(); });
            } else if (route.startsWith("cfsnormal:")) {   // WXQT_OPEN=cfsnormal:<variable key>:<out.png>[:<lead month>]: the CFS normal at 1 degree beside the same on a 2 degree grid, and their difference
                const auto parts = route.split(':');
                const auto * variable = UtilityCfs::find(parts.value(1, "t2m").toStdString());
                UtilityCfs::Run run;
                std::string error;
                GfsGrid::Grid full;
                const int lead = parts.value(3, "1").toInt();
                if (variable != nullptr && UtilityCfs::latestRun(run) && UtilityCfs::climatology(*variable, run, lead, false, 1999, full, error)) {
                    // the 2 degree grid: the mean of each block of four cells
                    GfsGrid::Grid coarse;
                    coarse.columns = full.columns / 2;
                    coarse.rows = full.rows / 2;
                    coarse.step = full.step * 2.0;
                    coarse.lon0 = full.lon0 + full.step / 2.0;
                    coarse.lat0 = full.lat0 - full.step / 2.0;
                    coarse.values.assign(static_cast<size_t>(coarse.columns) * static_cast<size_t>(coarse.rows), std::nanf(""));
                    for (int r = 0; r < coarse.rows; r++) {
                        for (int c = 0; c < coarse.columns; c++) {
                            double sum = 0.0;
                            int n = 0;
                            for (int dr = 0; dr < 2; dr++) {
                                for (int dc = 0; dc < 2; dc++) {
                                    const float v = full.at(c * 2 + dc, r * 2 + dr);
                                    if (!std::isnan(v)) {
                                        sum += v;
                                        n++;
                                    }
                                }
                            }
                            if (n > 0) {
                                coarse.values[static_cast<size_t>(r) * static_cast<size_t>(coarse.columns) + static_cast<size_t>(c)] = static_cast<float>(sum / n);
                            }
                        }
                    }
                    // back to 1 degree cells (bicubic) and the difference
                    GfsGrid::Grid back = full, diff = full;
                    double sumSquare = 0.0, biggest = 0.0, sumAbs = 0.0, usSquare = 0.0, usBiggest = 0.0;
                    size_t count = 0, usCount = 0;
                    for (int r = 0; r < full.rows; r++) {
                        for (int c = 0; c < full.columns; c++) {
                            const double lon = full.lon0 + c * full.step, lat = full.lat0 - r * full.step;
                            const float b = coarse.sampleCubic(lon, lat), f = full.at(c, r);
                            const size_t i = static_cast<size_t>(r) * static_cast<size_t>(full.columns) + static_cast<size_t>(c);
                            back.values[i] = b;
                            diff.values[i] = b - f;
                            if (!std::isnan(b) && !std::isnan(f)) {
                                const double d = b - f;
                                sumSquare += d * d;
                                sumAbs += std::abs(d);
                                biggest = std::max(biggest, std::abs(d));
                                count++;
                                if (lat > 24.0 && lat < 50.0 && lon > 235.0 - 360.0 && lon < 294.0 - 360.0 || lat > 24.0 && lat < 50.0 && lon > 235.0 && lon < 294.0) {   // the contiguous United States
                                    usSquare += d * d;
                                    usBiggest = std::max(usBiggest, std::abs(d));
                                    usCount++;
                                }
                            }
                        }
                    }
                    const auto fullPacked = qCompress(QByteArray::fromStdString(GfsClimate::pack(full)), 6).size();
                    const auto coarsePacked = qCompress(QByteArray::fromStdString(GfsClimate::pack(coarse)), 6).size();
                    qWarning("cfsnormal: %s lead %d: 1 degree %lld bytes stored, 2 degree %lld bytes (%.0f%%); 2 degree back on 1 degree minus the full: mean |d| %.3f, rms %.3f, largest %.2f %s",
                             variable->key.c_str(), lead, static_cast<long long>(fullPacked), static_cast<long long>(coarsePacked), 100.0 * static_cast<double>(coarsePacked) / static_cast<double>(fullPacked), sumAbs / static_cast<double>(count),
                             std::sqrt(sumSquare / static_cast<double>(count)), biggest, variable->units.c_str());
                    qWarning("cfsnormal: over the contiguous United States: rms %.3f, largest %.2f %s (%zu cells)", std::sqrt(usSquare / static_cast<double>(std::max<size_t>(1, usCount))), usBiggest, variable->units.c_str(), usCount);
                    // three maps, the difference at a tenth of the range of the field
                    double lo = 1e30, hi = -1e30;
                    for (const float v : full.values) {
                        if (!std::isnan(v)) {
                            lo = std::min<double>(lo, v);
                            hi = std::max<double>(hi, v);
                        }
                    }
                    const auto shade = [] (double f) {   // blue to red
                        f = std::clamp(f, 0.0, 1.0);
                        return f < 0.5 ? qRgb(static_cast<int>(40 + 430 * f), static_cast<int>(80 + 340 * f), static_cast<int>(200 + 50 * f)) : qRgb(static_cast<int>(250 - 60 * (f - 0.5) * 2), static_cast<int>(250 - 210 * (f - 0.5) * 2), static_cast<int>(250 - 210 * (f - 0.5) * 2));
                    };
                    const int w = full.columns * 2, h = full.rows * 2;
                    QImage out{w, h * 3 + 90, QImage::Format_RGB32};
                    out.fill(Qt::white);
                    const auto paintMap = [&] (const GfsGrid::Grid& g, int top, double a, double b, bool differenceMap) {
                        for (int y = 0; y < h; y++) {
                            for (int x = 0; x < w; x++) {
                                const float v = g.at(x / 2, y / 2);
                                out.setPixel(x, top + y, std::isnan(v) ? qRgb(230, 230, 230) : shade((v - a) / (b - a)));
                            }
                        }
                        Q_UNUSED(differenceMap)
                    };
                    paintMap(full, 30, lo, hi, false);
                    paintMap(back, 60 + h, lo, hi, false);
                    const double range = std::max(0.2, biggest);
                    paintMap(diff, 90 + 2 * h - 30, -range, range, true);
                    QPainter label{&out};
                    label.setPen(Qt::black);
                    label.drawText(8, 20, QString{"%1, lead %2: the CFS normal at 1 degree (%3 to %4 %5)"}.arg(variable->label.c_str()).arg(lead).arg(lo, 0, 'f', 0).arg(hi, 0, 'f', 0).arg(variable->units.c_str()));
                    label.drawText(8, 50 + h, "the same through a 2 degree grid (block mean, bicubic back)");
                    label.drawText(8, 80 + 2 * h - 30 + 0, QString{"2 degree minus 1 degree, blue to red = -%1 to +%1 %2"}.arg(range, 0, 'f', 2).arg(variable->units.c_str()));
                    label.end();
                    out.save(parts.value(2, "/tmp/cfsnormal.png"));
                } else {
                    qWarning("cfsnormal: %s", error.c_str());
                }
                QTimer::singleShot(100, [] { QApplication::quit(); });
            } else if (route.startsWith("gfsprobe")) {   // WXQT_OPEN=gfsprobe: the newest GFS runs' 2 m temperature at Kansas City every 6 hours to 5 days: how many values each could read
                UtilityCfs::Run run;
                std::vector<int> hours;
                for (int h = 6; h <= 120; h += 6) {
                    hours.push_back(h);
                }
                if (UtilityCfs::gfsLatestRun(run)) {
                    for (const auto& past : UtilityCfs::recentRuns(run, 8, 6)) {
                        std::vector<float> values;
                        std::string error;
                        const bool ok = UtilityCfs::gfsPointSeries(past, UtilityCfs::gfsVariables().front(), hours, 39.1, -94.6, values, error);
                        QString line;
                        int good = 0;
                        for (size_t i = 0; i < values.size(); i++) {
                            good += std::isnan(values[i]) ? 0 : 1;
                            line += std::isnan(values[i]) ? " -" : " +";
                        }
                        qWarning("gfsprobe: run %s ok=%d %d of %zu [%s]%s", UtilityCfs::runText(past).c_str(), ok ? 1 : 0, good, values.size(), error.c_str(), qPrintable(line));
                    }
                }
                QTimer::singleShot(100, [] { QApplication::quit(); });
            } else if (route.startsWith("mrmssection:")) {   // WXQT_OPEN=mrmssection:<lat A>:<lon A>:<lat B>:<lon B>[:<field 0-2>]: the radar cross section along that line
                const auto parts = route.split(':');
                (new MrmsSectionViewer{&w, {parts.value(1).toDouble(), parts.value(2).toDouble()}, {parts.value(3).toDouble(), parts.value(4).toDouble()}})->showField(parts.value(5).toInt());
            } else if (route.startsWith("cfsplume")) {   // WXQT_OPEN=cfsplume[:<cfs|gfs>:<runs>:<hours between>]: the plume window
                const auto parts = route.split(':');
                auto * plume = new CfsPlumeViewer{&w, 39.1, -94.6, parts.value(1, "gefs")};
                if (parts.size() > 2) {
                    plume->choose(parts.value(1), parts.value(2, "4").toInt(), parts.value(3, "6").toInt(), parts.value(4, "0").toInt());
                }
            } else if (route.startsWith("modelbias")) {   // WXQT_OPEN=modelbias[:<lat>:<lon>:<model A>:<model B>:<variable id>:<days>:<lead>:<out.png>]: how wrong two models have been at a place, saved as a picture when it is read, then quits
                const auto parts = route.split(':');
                auto * viewer = new ModelBiasViewer{&w, parts.value(1, "39.1").toDouble(), parts.value(2, "-94.6").toDouble(), parts.value(3, "ecmwf_ifs025").toStdString(), parts.value(4, "gfs_global").toStdString(),
                                                    parts.value(5, "temperature_2m").toStdString(), parts.value(6, "30").toInt(), parts.value(7, "3").toInt()};
                viewer->setLowerView(qEnvironmentVariableIntValue("WXQT_EVOLUTION"));   // WXQT_EVOLUTION=1: the lower chart shows how each day's forecast changed over the leads
                viewer->setJudge(qEnvironmentVariableIntValue("WXQT_JUDGE"));   // WXQT_JUDGE=1|2|3: judged on the nearest station's daily highs, lows or rain (0: ERA5)
                const auto out = parts.value(8);
                if (!out.isEmpty()) {
                    auto * timer = new QTimer{viewer};
                    timer->setInterval(500);
                    int waited = 0;
                    int pick = qEnvironmentVariableIsSet("WXQT_STATION_PICK") ? qEnvironmentVariableIntValue("WXQT_STATION_PICK") : -1;   // WXQT_STATION_PICK=<n>: after the first result, the n-th station of the menu
                    QObject::connect(timer, &QTimer::timeout, viewer, [viewer, out, timer, waited, pick]() mutable {
                        const auto text = viewer->statusText();
                        if (pick >= 0 && !text.isEmpty() && !text.startsWith("reading")) {
                            fprintf(stderr, "modelbias: %s\nmodelbias stations: %s\n", qPrintable(text), qPrintable(viewer->stationMenu()));
                            if (!viewer->pickStation(pick)) {
                                fprintf(stderr, "modelbias: no station %d in the menu\n", pick);
                            }
                            pick = -1;
                            waited = 0;
                            return;
                        }
                        if ((!text.isEmpty() && !text.startsWith("reading")) || ++waited > 80) {
                            viewer->picture().save(out);
                            fprintf(stderr, "modelbias: %s\n", qPrintable(text));
                            timer->stop();
                            if (qEnvironmentVariableIsSet("WXQT_WHY")) {   // WXQT_WHY=1: the maps of the day where the two errors were furthest apart (the status line says which), after a few seconds
                                viewer->why();
                                fprintf(stderr, "modelbias: %s\n", qPrintable(viewer->statusText()));
                                QTimer::singleShot(5000, qApp, &QCoreApplication::quit);
                            } else {
                                QTimer::singleShot(200, qApp, &QCoreApplication::quit);
                            }
                        }
                    });
                    timer->start();
                }
            } else if (route.startsWith("modelcompare")) {   // WXQT_OPEN=modelcompare[:<lat>:<lon>:<model A>:<model B>:<variable id, e.g. temperature_2m, precipitation, wind_gusts_10m>:<out.png>[:why]]: two ensembles compared at a place, saved as a picture a few seconds after it opens (`why` also opens the maps), then quits
                const auto parts = route.split(':');
                auto * viewer = new ModelCompareViewer{&w, parts.value(1, "39.1").toDouble(), parts.value(2, "-94.6").toDouble(), parts.value(3, "ecmwf_ifs025").toStdString(), parts.value(4, "gfs025").toStdString(), parts.value(5, "temperature_2m").toStdString()};
                viewer->setSpread(qEnvironmentVariableIntValue("WXQT_SPREAD"));   // WXQT_SPREAD=1: every member drawn (2: with the bands; 3: box and whisker every 12 hours)
                const auto out = parts.value(6);
                if (!out.isEmpty()) {
                    auto * timer = new QTimer{viewer};
                    timer->setInterval(500);
                    int waited = 0;
                    const bool opensMaps = parts.value(7) == "why";
                    QObject::connect(timer, &QTimer::timeout, viewer, [viewer, out, timer, waited, opensMaps]() mutable {
                        const auto text = viewer->statusText();
                        if ((!text.isEmpty() && !text.startsWith("reading")) || ++waited > 60) {
                            viewer->picture().save(out);
                            fprintf(stderr, "modelcompare: %s\n", qPrintable(text));
                            timer->stop();
                            if (qEnvironmentVariableIsSet("WXQT_ALL")) {   // WXQT_ALL=1: then the window of every ensemble at the time picked (the day with the largest difference), saved as <out>.all.png
                                viewer->allShown = [out] (QWidget * window) {
                                    QTimer::singleShot(800, window, [window, out] {
                                        window->grab().save(out + ".all.png");
                                        QCoreApplication::quit();
                                    });
                                };
                                viewer->allModels();
                            } else if (opensMaps) {
                                auto * maps = viewer->why();
                                fprintf(stderr, "modelcompare: %s\n", qPrintable(viewer->statusText()));
                                QTimer::singleShot(70000, qApp, [maps, out] {
                                    if (maps != nullptr) {
                                        maps->grab().save(out + ".map.png");
                                    }
                                    QCoreApplication::quit();
                                });
                            } else {
                                QTimer::singleShot(200, qApp, &QCoreApplication::quit);
                            }
                        }
                    });
                    timer->start();
                }
            } else if (route.startsWith("ensemblepct")) {   // WXQT_OPEN=ensemblepct[:<lat>:<lon>:<model id>:<out.png>]: the ensemble percentiles window (saved as a picture a few seconds after it opens, then quits)
                const auto parts = route.split(':');
                auto * viewer = new EnsemblePercentileViewer{&w, parts.value(1, "39.1").toDouble(), parts.value(2, "-94.6").toDouble(), parts.value(3, "gfs025").toStdString()};
                const auto out = parts.value(4);
                if (!out.isEmpty()) {
                    auto * timer = new QTimer{viewer};
                    timer->setInterval(500);
                    int waited = 0;
                    QObject::connect(timer, &QTimer::timeout, viewer, [viewer, out, timer, waited]() mutable {
                        const auto text = viewer->statusText();
                        if ((!text.isEmpty() && !text.startsWith("reading")) || ++waited > 60) {
                            viewer->picture().save(out);
                            fprintf(stderr, "ensemblepct: %s\n", qPrintable(text));
                            timer->stop();
                            QTimer::singleShot(200, qApp, &QCoreApplication::quit);
                        }
                    });
                    timer->start();
                }
            } else if (route.startsWith("storm:")) {   // WXQT_OPEN=storm:<basin>:<NHC id>: the track map on that storm
                new HurricaneViewer{&w, route.section(':', 1, 1).toStdString(), route.section(':', 2, 2).toStdString()};
            } else if (route.startsWith("systemmap:")) {   // WXQT_OPEN=systemmap:<ATCF id>:lat:lon:km: the master map of an other-basin storm, ensemble tracks of that system only
                auto * map = new MasterMapViewer{&w};
                map->openAt(QDateTime::currentDateTimeUtc(), route.section(':', 2, 2).toDouble(), route.section(':', 3, 3).toDouble(), route.section(':', 4, 4).toDouble(),
                    {"tropical/world-storms", "tropical/spaghetti", "satellite/sar-winds"});
                map->showSystem(route.section(':', 1, 1).toStdString());
            } else if (route.startsWith("aceforecast")) {   // WXQT_OPEN=aceforecast: the ACE forecast of the Weather Lab large ensemble
                new AceForecastViewer{&w};
            } else if (route.startsWith("hafs:")) {   // WXQT_OPEN=hafs:<NHC id>: the hurricane model screen on that storm
                Utility::writePref("NCEP", "HAFSA");
                Utility::writePref("MODELNCEPPARAMLASTUSED", qEnvironmentVariable("WXQT_PARAM", "wind_mslp").toStdString());
                Utility::writePref("MODELNCEPSECTORLASTUSED", Hafs::modelId(route.section(':', 1, 1).toStdString()));
                new ModelViewer{&w, "NCEP"};
            } else if (route.startsWith("hafsintensity:")) {   // WXQT_OPEN=hafsintensity:<model id, e.g. 15e>: the intensity of that storm from HAFS-A and HAFS-B
                const auto storm = route.section(':', 1, 1).toStdString();
                std::string cycle, other;
                const auto a = GfsRender::hafsTrack("HAFSA", storm, cycle), b = GfsRender::hafsTrack("HAFSB", storm, other);
                new HafsIntensityViewer{&w, storm, a, b, cycle};
            } else if (route.startsWith("catalogcheck:")) {   // WXQT_OPEN=catalogcheck:<model, or * for every one>:<out.json>: the product catalogue against each model's newest files (Gone / Not cataloged), a line for each model on stderr, then quits
                const auto parts = route.split(':');
                const auto wanted = parts.value(1).toStdString();
                const auto out = parts.value(2);
                std::vector<std::string> models;
                for (const auto& def : GfsModels::all()) {
                    if (wanted == "*" ? !def.storm : def.id == wanted) {
                        models.push_back(def.id);
                    }
                }
                QTimer::singleShot(500, &a, [models, out, &a] {
                    std::thread{[models, out, &a] {
                        std::vector<CatalogCheck::Report> reports(models.size());
                        std::atomic<size_t> next{0};
                        std::vector<std::thread> workers;
                        for (int w = 0; w < 6; w++) {
                            workers.emplace_back([&] {
                                GfsRender::Session session;
                                for (size_t i = next++; i < models.size(); i = next++) {
                                    reports[i] = GfsRender::checkCatalog(session, models[i]);
                                    fprintf(stderr, "catalog %-14s %s\n", models[i].c_str(), reports[i].summary().c_str());
                                }
                            });
                        }
                        for (auto& t : workers) {
                            t.join();
                        }
                        QJsonArray all;
                        for (const auto& r : reports) {
                            all.append(CatalogCheck::toJson(r));
                        }
                        QFile file{out};
                        if (file.open(QIODevice::WriteOnly)) {
                            file.write(QJsonDocument{all}.toJson());
                        }
                        QMetaObject::invokeMethod(&a, [&a] { QTimer::singleShot(200, &a, &QCoreApplication::quit); }, Qt::QueuedConnection);
                    }}.detach();
                });
            } else if (route.startsWith("sourcecheck:")) {   // WXQT_OPEN=sourcecheck:<model, or * for every one>:<out.json>: Settings' source check without the page (the state of each model's source: OK, Late, Moved, Changed, Failing, Down, Retired), kept in servers-status.json, then quits
                const auto parts = route.split(':');
                const auto wanted = parts.value(1).toStdString();
                const auto out = parts.value(2);
                std::vector<std::string> models;
                for (const auto& def : GfsModels::all()) {
                    if (wanted == "*" ? !def.storm : def.id == wanted) {
                        models.push_back(def.id);
                    }
                }
                QTimer::singleShot(500, &a, [models, out, &a] {
                    std::thread{[models, out, &a] {
                        std::vector<GfsRender::SourceCheck> checks(models.size());
                        std::atomic<size_t> next{0};
                        std::vector<std::thread> workers;
                        for (int w = 0; w < 4; w++) {
                            workers.emplace_back([&] {
                                GfsRender::Session session;
                                for (size_t i = next++; i < models.size(); i = next++) {
                                    checks[i] = GfsRender::checkSource(session, models[i]);
                                    const auto entry = ServerStatus::entry(models[i]);
                                    fprintf(stderr, "source %-14s %-8s %s\n", models[i].c_str(), ServerStatus::name(ServerStatus::stateOf(entry, QDateTime::currentDateTimeUtc())).c_str(), checks[i].detail.c_str());
                                }
                            });
                        }
                        for (auto& t : workers) {
                            t.join();
                        }
                        QJsonArray all;
                        for (const auto& c : checks) {
                            const auto entry = ServerStatus::entry(c.model);
                            QJsonObject o;
                            o["model"] = QString::fromStdString(c.model);
                            o["ok"] = c.ok;
                            o["skipped"] = c.skipped;
                            o["run"] = QString::fromStdString(c.run);
                            o["detail"] = QString::fromStdString(c.detail);
                            o["state"] = QString::fromStdString(ServerStatus::name(ServerStatus::stateOf(entry, QDateTime::currentDateTimeUtc())));
                            o["server"] = QString::fromStdString(entry.server);
                            o["moved_to"] = QString::fromStdString(entry.movedTo);
                            all.append(o);
                        }
                        QFile file{out};
                        if (file.open(QIODevice::WriteOnly)) {
                            file.write(QJsonDocument{all}.toJson());
                        }
                        QMetaObject::invokeMethod(&a, [&a] { QTimer::singleShot(200, &a, &QCoreApplication::quit); }, Qt::QueuedConnection);
                    }}.detach();
                });
            } else if (route.startsWith("helppage:")) {   // WXQT_OPEN=helppage:<topic>:<out.png> (guide:server-file, guide:editing-rules, guide:chart-files, guide:model-files, add, sources, model:GFS): the Help window on that page, saved, then quits
                const auto parts = route.split(':');
                auto * help = new HelpViewer{&w, route.section(':', 1, 2).section(':', 0, 1).toStdString()};
                const auto file = route.section(':', 3, 3);
                QTimer::singleShot(1500, help, [help, file] { help->grab().save(file); QTimer::singleShot(200, qApp, &QCoreApplication::quit); });
            } else if (route.startsWith("cataloguepage:")) {   // WXQT_OPEN=cataloguepage:<model>:<filter 0-4>:<out.png> (WXQT_MAKE=1: a chart is made from the first row): Settings > Catalogue after its check, saved, then quits
                auto * box = new SettingsCatalogueBox;
                box->resize(1100, 720);
                box->show();
                const auto parts = route.split(':');
                box->run(parts.value(1, "GFS"), parts.value(2, "0").toInt(), qEnvironmentVariableIsSet("WXQT_MAKE"));
                const auto out = parts.value(3);
                auto * timer = new QTimer{box};
                timer->setInterval(1000);
                int waited = 0;
                QObject::connect(timer, &QTimer::timeout, box, [box, out, timer, waited]() mutable {
                    const auto text = box->statusText();
                    const bool done = text.startsWith("Written") || text.startsWith("Not checked") || (!qEnvironmentVariableIsSet("WXQT_MAKE") && text.contains(", run "));
                    if (done || ++waited > 150) {
                        box->grab().save(out);
                        fprintf(stderr, "cataloguepage: %s\n", qPrintable(text));
                        timer->stop();
                        QTimer::singleShot(200, qApp, &QCoreApplication::quit);
                    }
                });
                timer->start();
            } else if (route.startsWith("serverspage:")) {   // WXQT_OPEN=serverspage:<out.png>: the Model Sources settings tab (the servers by name above the models' check), saved a moment after it opens
                auto * box = new SettingsSourcesBox;
                box->resize(1100, 720);
                box->show();
                const auto file = route.section(':', 1, 1);
                const int wait = qEnvironmentVariableIntValue("WXQT_WAIT");   // WXQT_WAIT=<seconds>: the tab's check of every model is run first, and the picture is taken that long after
                if (wait > 0) {
                    box->entered();
                }
                QTimer::singleShot(wait > 0 ? wait * 1000 : 1500, box, [box, file] { box->grab().save(file); QTimer::singleShot(200, qApp, &QCoreApplication::quit); });
            } else if (route.startsWith("crosspicker:")) {   // WXQT_OPEN=crosspicker:<out.png>[:<model to start on>]: the "Another model's field" dialog as it opens, saved, then closed
                const auto file = route.section(':', 1, 1);
                const auto start = route.section(':', 2, 2);
                QTimer::singleShot(1500, &a, [file] {
                    if (auto * dialog = QApplication::activeModalWidget()) {
                        dialog->grab().save(file);
                        dialog->close();
                    }
                    QTimer::singleShot(300, qApp, &QCoreApplication::quit);
                });
                std::string crossFill = start.isEmpty() ? std::string{} : start.toStdString() + ":";
                bool fade = true;
                ChartPickers::chooseCrossFill(&w, "GFS", crossFill, fade);
            } else if (route.startsWith("pagelink:")) {   // WXQT_OPEN=pagelink:<yyyyMMddHH valid>:<area>:<source>[:<source> ...]: the model screen opened at that time and area, then each next source 25 s later; what is on show to stderr before each change
                const auto parts = route.split(':');
                auto when = QDateTime::fromString(parts.value(1), "yyyyMMddHH");
                when.setTimeZone(QTimeZone::utc());
                auto * screen = new ModelScreen{&w, parts.value(3, "NCEP").toStdString(), {when, parts.value(2).toStdString()}};
                for (int i = 3; i < parts.size(); i++) {
                    QTimer::singleShot(25000 * (i - 2), screen, [screen, parts, i] {
                        std::fprintf(stderr, "PAGELINK %s: %s\n", parts[i].toStdString().c_str(), screen->windowTitle().toStdString().c_str());
                        if (i + 1 < parts.size()) {
                            screen->showSource(parts[i + 1].toStdString());
                        }
                    });
                }
            } else if (route.startsWith("modelpicker:")) {   // WXQT_OPEN=modelpicker:<GFS|RRFS|GEFS ...>: the model screen on that model with its chart picker open
                Utility::writePref("NCEP", route.section(':', 1, 1).toStdString());
                Utility::writePref("MODELNCEPPARAMLASTUSED", qEnvironmentVariable("WXQT_PARAM", "500_wnd_ht").toStdString());   // WXQT_PARAM=<chart id>: open on that chart
                Utility::writePref("MODELNCEPSECTORLASTUSED", "CONUS");
                auto * viewer = new ModelViewer{&w, qEnvironmentVariable("WXQT_TYPE", "NCEP").toStdString()};   // WXQT_TYPE=NCEPMAG: the page of the model guidance site's pictures
                if (qEnvironmentVariableIsSet("WXQT_OVERLAYS")) {   // WXQT_OVERLAYS=<id,id ...>: 12 s in those lines and barbs are ticked in the chart picker's way
                    std::vector<std::string> ids;
                    for (const auto& id : qEnvironmentVariable("WXQT_OVERLAYS").split(',', Qt::SkipEmptyParts)) {
                        ids.push_back(id.toStdString());
                    }
                    QTimer::singleShot(12000, viewer, [viewer, ids] { viewer->setOverlays(ids); });
                }
                if (qEnvironmentVariableIsSet("WXQT_RUNSWITCH")) {   // WXQT_RUNSWITCH=<time index>:<run index>: 12 s in that hour is picked, then that run, and the valid time before and after goes to stderr
                    const auto parts = qEnvironmentVariable("WXQT_RUNSWITCH").split(':');
                    QTimer::singleShot(12000, viewer, [viewer, parts] { viewer->runSwitchTest(parts.value(0).toInt(), parts.value(1).toInt()); });
                }
                if (const auto cross = qEnvironmentVariable("WXQT_CROSS"); cross.contains(':')) {   // WXQT_CROSS=<model>:<chart id> (WXQT_CROSS_FADE=1): 8 s in, another model's field over the chart (and on the tiles)
                    QTimer::singleShot(8000, viewer, [viewer, cross] { viewer->setCrossFill(cross.toStdString(), qEnvironmentVariableIsSet("WXQT_CROSS_FADE")); });
                }
                if (qEnvironmentVariableIsSet("WXQT_TILE_MODEL")) {   // WXQT_TILE_MODEL=<tile 1-3>:<model>[:<yyyyMMddHH>]: 12 s in that tile shows that model (and run)
                    const auto parts = qEnvironmentVariable("WXQT_TILE_MODEL").split(':');
                    QTimer::singleShot(12000, viewer, [viewer, parts] { viewer->setTileModel(parts.value(0).toInt(), parts.value(1).toStdString(), parts.value(2).toStdString()); });
                }
                if (qEnvironmentVariableIsSet("WXQT_TILE_BARBS")) {   // WXQT_TILE_BARBS=<tile 1-3>:<main|none|barbs id>: 18 s in that pane's barbs are set
                    const auto parts = qEnvironmentVariable("WXQT_TILE_BARBS").split(':');
                    QTimer::singleShot(18000, viewer, [viewer, parts] { viewer->setTileBarbs(parts.value(0).toInt(), parts.value(1).toStdString()); });
                }
                if (qEnvironmentVariableIsSet("WXQT_TILE_RUN")) {   // WXQT_TILE_RUN=<tile 1-3>:<yyyyMMddHH>: 12 s in that tile's model is drawn from that run (captions printed after)
                    const auto parts = qEnvironmentVariable("WXQT_TILE_RUN").split(':');
                    QTimer::singleShot(12000, viewer, [viewer, parts] { viewer->setTileRun(parts.value(0).toInt(), parts.value(1).toStdString()); });
                    QTimer::singleShot(24000, viewer, [viewer] { std::fprintf(stderr, "TILES: %s\n", viewer->tileCaptions().c_str()); });
                }
                if (qEnvironmentVariableIsSet("WXQT_SIZE_REPORT")) {   // WXQT_SIZE_REPORT=1: 20 s in the size of the chart on view, to stderr
                    QTimer::singleShot(20000, viewer, [viewer] { std::fprintf(stderr, "VIEWSIZE %d x %d\n", viewer->shownPictureSize().width(), viewer->shownPictureSize().height()); });
                }
                if (qEnvironmentVariableIsSet("WXQT_SUBHOURLY")) {   // WXQT_SUBHOURLY=1: 14 s in the "15 minute fields..." button is pressed (the window opens on what is on view)
                    QTimer::singleShot(14000, viewer, [viewer] { viewer->openSubhourly(); });
                    QTimer::singleShot(40000, viewer, [] {
                        for (auto * widget : QApplication::allWidgets()) {
                            if (const auto * sub = dynamic_cast<SubhourlyViewer *>(widget)) {
                                std::fprintf(stderr, "SUBHOURLY: %s\n", sub->summary().c_str());
                            }
                        }
                    });
                }
                if (qEnvironmentVariableIsSet("WXQT_NOTICE")) {   // WXQT_NOTICE=<text>: 12 s in the card over the picture with that text (\n for a new line)
                    QTimer::singleShot(12000, viewer, [viewer] { viewer->noticeTest(qEnvironmentVariable("WXQT_NOTICE").replace("\\n", "\n").toStdString()); });
                }
                if (qEnvironmentVariableIsSet("WXQT_HOVER")) {   // WXQT_HOVER=<fx>:<fy>: 14 s in the read-out is shown at that point of the picture (and of the tiles), for a picture
                    const auto at = qEnvironmentVariable("WXQT_HOVER").split(':');
                    QTimer::singleShot(14000, viewer, [viewer, at] { viewer->hoverAt(at.value(0).toDouble(), at.value(1).toDouble()); });
                }
                if (qEnvironmentVariableIsSet("WXQT_CLICK")) {   // WXQT_CLICK=<fx>:<fy>[:area]: 10 s in a click at that point of the picture (and the "Area around point" button with :area)
                    const auto at = qEnvironmentVariable("WXQT_CLICK").split(':');
                    QTimer::singleShot(10000, viewer, [viewer, at] { viewer->clickAt(at.value(0).toDouble(), at.value(1).toDouble(), at.value(2) == "area"); });
                }
                if (qEnvironmentVariableIsSet("WXQT_NEXT_PARAM")) {   // WXQT_NEXT_PARAM=<chart id>: 12 s in the main chart is changed to it as the picker would, and the tile captions are printed before and after
                    QTimer::singleShot(10000, viewer, [viewer] { std::fprintf(stderr, "TILES before: %s\n", viewer->tileCaptions().c_str()); });
                    QTimer::singleShot(12000, viewer, [viewer] { viewer->chooseChart(qEnvironmentVariable("WXQT_NEXT_PARAM").toStdString()); });
                    QTimer::singleShot(20000, viewer, [viewer] { std::fprintf(stderr, "TILES after: %s\n", viewer->tileCaptions().c_str()); });
                }
                if (qEnvironmentVariableIsSet("WXQT_HIRES")) {   // WXQT_HIRES=<area>:<size>:<out.png>: the Hi-res... steps without the dialogs, after the chart is drawn
                    QTimer::singleShot(qEnvironmentVariableIntValue("WXQT_HIRES_WAIT") > 0 ? qEnvironmentVariableIntValue("WXQT_HIRES_WAIT") * 1000 : 12000, viewer, [viewer] { viewer->saveHighRes(); });
                }
                if (qEnvironmentVariable("WXQT_PICK") == "list") {   // WXQT_PICK=list: every chart of the model with its picker group, to stdout
                    QTimer::singleShot(qEnvironmentVariableIntValue("WXQT_PICK_WAIT") * 1000, viewer, [viewer] {   // (WXQT_PICK_WAIT=<s>: after the run's index has said which charts it lacks)
                        std::fputs(viewer->chartListing().c_str(), stdout);
                        std::fflush(stdout);
                        QTimer::singleShot(0, qApp, &QCoreApplication::quit);
                    });
                }
                qEnvironmentVariable("WXQT_PICK") == "net" ? (NetStatus::show(viewer), opened = NetStatus::current(), void()) : qEnvironmentVariable("WXQT_PICK") == "sector" ? viewer->showSectorPicker() : qEnvironmentVariable("WXQT_PICK") == "model" ? viewer->showModelPicker() : qEnvironmentVariable("WXQT_PICK") == "late" ? QTimer::singleShot(qEnvironmentVariableIntValue("WXQT_PICK_WAIT") * 1000, viewer, [viewer] { viewer->showPicker(); }) : viewer->showPicker();   // WXQT_PICK=late: the chart picker after WXQT_PICK_WAIT seconds (once the run has said which charts it lacks)   // WXQT_PICK=sector: the area picker
                if (qEnvironmentVariable("WXQT_PICK") == "checks") {   // WXQT_PICK=checks: the checks picker (Checks...) as well; WXQT_PICKER_PNG with WXQT_PICKER_TITLE="as checks" saves its picture
                    viewer->showChecks();
                }
                if (qEnvironmentVariable("WXQT_PICK") == "levels") {   // WXQT_PICK=levels: the picker's "850/700/500 wind" clicked
                    QTimer::singleShot(800, viewer, [viewer] {
                        for (auto * button : viewer->findChildren<QPushButton *>()) {
                            if (button->text().startsWith(qEnvironmentVariable("WXQT_PICK_BUTTON", "850/700/500"))) {
                                button->click();
                            }
                        }
                    });
                }
                if (qEnvironmentVariable("WXQT_PICK") == "precip") {   // WXQT_PICK=precip: the chart picker's "Precip by parts..." opened
                    QTimer::singleShot(800, viewer, [viewer] {
                        for (auto * button : viewer->findChildren<QPushButton *>()) {
                            if (button->text().startsWith("Precip by parts")) {
                                button->click();
                            }
                        }
                    });
                }
                if (const auto file = qEnvironmentVariable("WXQT_PICKER_PNG"); !file.isEmpty()) {   // a picture of the picker itself (WXQT_PICKER_TITLE: the one whose title has this)
                    QTimer::singleShot(qEnvironmentVariableIntValue("WXQT_PICKER_MS") > 0 ? qEnvironmentVariableIntValue("WXQT_PICKER_MS") : 3000, viewer, [viewer, file] {   // (WXQT_PICKER_MS: another moment)
                        for (auto * picker : viewer->findChildren<QDialog *>()) {
                            if (qEnvironmentVariable("WXQT_PICKER_TITLE").isEmpty() || picker->windowTitle().contains(qEnvironmentVariable("WXQT_PICKER_TITLE"))) {
                                if (qEnvironmentVariableIsSet("WXQT_PICKER_EXTRAS")) {   // WXQT_PICKER_EXTRAS=1: the "Add fields to the chart" section opened (taller picture)
                                    for (auto * button : picker->findChildren<QPushButton *>()) {
                                        if (button->text().contains("Add fields to the chart") && button->text().startsWith(QString::fromUtf8("\u25B8"))) {
                                            button->click();
                                        }
                                    }
                                    picker->resize(picker->width(), 1400);
                                    QApplication::processEvents();
                                }
                                if (const auto chance = qEnvironmentVariable("WXQT_PICKER_CHANCE"); chance.contains(',')) {   // WXQT_PICKER_CHANCE=<Wind>,<4-hour>: the SPC chance dropdowns set as a click would
                                    for (auto * box : picker->findChildren<QComboBox *>()) {
                                        for (const auto& [text, at] : {std::pair{chance.section(',', 0, 0), 0}, std::pair{chance.section(',', 1, 1), 1}}) {
                                            const int index = box->findText(text);
                                            if (index >= 0 && box->findText(at == 0 ? "Thunderstorm" : "4-hour") >= 0) {
                                                box->setCurrentIndex(index);
                                                emit box->activated(index);
                                            }
                                        }
                                    }
                                }
                                picker->grab().save(file);
                            }
                        }
                    });
                }
            } else if (route.startsWith("sunloop:")) {   // WXQT_OPEN=sunloop:<band, e.g. He304>: the pictures the 24 hour loop of the Sun takes, listed
                const auto urls = UtilityGoes::getAnimation(route.section(':', 1, 1).toStdString(), "SUVI", 48);
                for (const auto& url : urls) {
                    std::fprintf(stderr, "SUNLOOP %s\n", url.c_str());
                }
                new GoesViewer{&w, "", route.section(':', 1, 1).toStdString(), "SUVI", false};
            } else if (route.startsWith("pointmenu:")) {   // WXQT_OPEN=pointmenu:<lat>:<lon>[:forecast]: the master map with the menu of a right click there, or its forecast
                const auto parts = route.split(':');
                auto * map = MasterMapViewer::openLayers(&w, {}, "CONUS");
                QTimer::singleShot(3000, map, [map, parts] {
                    map->pointMenu(parts.value(1).toDouble(), parts.value(2).toDouble());
                    if (parts.value(3) == "forecast") {
                        for (auto * action : map->findChildren<QAction *>()) {
                            if (action->text() == "Forecast for this point") {
                                action->trigger();
                                break;
                            }
                        }
                    }
                });
            } else if (route.startsWith("goesbig:")) {   // WXQT_OPEN=goesbig:<sector>: the GOES viewer as the home screen thumbnail opens it (the size nearest 1200 pixels wide)
                auto * goes = new GoesViewer{&w, "", "GEOCOLOR", route.section(':', 1, 1).toStdString(), false};
                goes->preferWidth(1200);
            } else if (route.startsWith("satcheck:")) {   // WXQT_OPEN=satcheck:<tle file>[:<hours since epoch, comma list>]: x y z (km) of each satellite, to compare with a reference SGP4
                QFile file{route.section(':', 1, 1)};
                file.open(QIODevice::ReadOnly);
                const auto sats = SatelliteOrbit::parseAll(file.readAll().toStdString());
                for (const auto& tle : sats) {
                    SatelliteOrbit::Propagator p{tle};
                    for (const double hours : {0.0, 6.0, 24.0, 48.0}) {
                        const auto s = p.at(tle.epochJd + hours / 24.0);
                        qWarning("satcheck %s %.0f %.4f %.4f %.4f %.6f %.6f %.6f", tle.name.c_str(), hours, s.x, s.y, s.z, s.vx, s.vy, s.vz);
                    }
                }
                QTimer::singleShot(100, [] { QApplication::quit(); });
            } else if (route == "severedashboard") {   // WXQT_OPEN=severedashboard: the Severe Dashboard on its own
                new SevereDashboard{nullptr};
            } else if (route.startsWith("satat:")) {   // WXQT_OPEN=satat:<catalog>:<lat>:<lon>:<yyyyMMddHHmm UTC>:<hours>: the passes of one satellite over a place, to check against a known time
                const auto parts = route.split(':');
                string problem;
                const auto tle = SatellitePasses::elements(parts.value(1).toInt(), problem);
                auto when = QDateTime::fromString(parts.value(4), "yyyyMMddHHmm");
                when.setTimeZone(QTimeZone::utc());
                SatelliteOrbit::Propagator propagator{tle};
                qWarning("satat %s epoch age %.1f days %s", tle.name.c_str(), when.toSecsSinceEpoch() / 86400.0 + 2440587.5 - tle.epochJd, problem.c_str());
                for (const auto& p : SatelliteOrbit::passes(propagator, parts.value(2).toDouble(), parts.value(3).toDouble(), when.toSecsSinceEpoch(), parts.value(5).toDouble(), {"SAR", 700, 0})) {
                    qWarning("satat pass %s  %.0f km %s", QDateTime::fromSecsSinceEpoch(p.time, QTimeZone::utc()).toString("yyyy-MM-dd HH:mm:ss").toUtf8().constData(), p.distanceKm, p.ascending ? "north" : "south");
                }
                QTimer::singleShot(100, [] { QApplication::quit(); });
            } else if (route.startsWith("satpass")) {   // WXQT_OPEN=satpass[:<storm id or place>]: the satellite pass schedule
                new SatellitePassViewer{&w, route.section(':', 1, 1).toStdString()};
            } else if (route.startsWith("ascat:")) {   // WXQT_OPEN=ascat:<ATCF id>: the ASCAT ultra high resolution winds of that storm (wp292026)
                new AscatUhrViewer{&w, route.section(':', 1, 1).toStdString()};
            } else if (route.startsWith("atcffeed:")) {   // WXQT_OPEN=atcffeed:<id>: the raw ATCF feed of a storm (wp292026, al932026)
                new AtcfFeedViewer{&w, route.section(':', 1, 1).toStdString(), route.section(':', 1, 1).toStdString()};
            } else if (route == "tropicalhub") {   // WXQT_OPEN=tropicalhub: the Tropical Hub
                Dashboards::openTropicalHub(&w);
            } else if (route.startsWith("cirastorm:")) {   // WXQT_OPEN=cirastorm:<id>:<title>: a storm's CIRA page (with the newest SAR winds)
                new CiraStorm{&w, route.section(':', 1, 1).toStdString(), route.section(':', 2).toStdString()};
            } else if (route == "tornadoyears") {   // WXQT_OPEN=tornadoyears: the tornado years ranked
                new TornadoYearsViewer{&w, TornadoData::load(), 0, std::string{}};
            } else if (route == "settings") {   // WXQT_OPEN=settings [WXQT_TAB=<n>]: the settings window (without the locations and the order tabs)
                new SettingsMain{&w, [] {}, false, false, nullptr};
            } else if (route == "cams") {   // WXQT_OPEN=cams: the NSSL CAMs pictures screen (MPAS, WRF, HRRR, RRFS)
                new CamsViewer{&w};
            } else if (route.startsWith("spcscreen:")) {   // WXQT_OPEN=spcscreen:<summary|day:N|fire|firesummary|tstorm|rainfall|reports|meso|compare|compmap>: that SPC screen (with its go-to list)
                const auto which = route.section(':', 1, 1);
                if (which == "summary") {
                    OutlookNav::open(&w, OutlookNav::SevereSummary);
                } else if (which == "day") {
                    OutlookNav::open(&w, OutlookNav::SevereDay, route.section(':', 2, 2).toInt());
                } else if (which == "fire") {
                    OutlookNav::open(&w, OutlookNav::FireDay, 0);
                } else if (which == "firesummary") {
                    OutlookNav::open(&w, OutlookNav::FireSummary);
                } else if (which == "tstorm") {
                    OutlookNav::open(&w, OutlookNav::Thunderstorm);
                } else if (which == "rainfall") {
                    OutlookNav::open(&w, OutlookNav::RainfallSummary);
                } else if (which == "reports") {
                    new SpcStormReports{&w, "today"};
                } else if (which == "meso") {
                    new SpcMeso{&w};
                } else if (which == "compare") {
                    new SvrComparison{&w};
                } else if (which == "images") {
                    OutlookNav::open(&w, OutlookNav::NationalImages);
                } else if (which == "compmap") {
                    new SpcCompMap{&w};
                }
            } else if (route.startsWith("swostate:")) {   // WXQT_OPEN=swostate:<day>: the SPC convective outlook's state graphics for that day
                OutlookNav::open(&w, OutlookNav::State, route.section(':', 1, 1).toInt());
            } else {
                w.openRoute(route.toStdString());
            }
            for (auto * widget : QApplication::topLevelWidgets()) {
                if (widget != &w && !before.contains(widget) && qobject_cast<QMainWindow *>(widget) != nullptr) {   // not a combo box's hidden popup
                    opened = widget;
                }
            }
        }
        if (const auto size = qEnvironmentVariable("WXQT_SIZE").split('x'); opened != nullptr && size.size() == 2) {
            opened->resize(size[0].toInt(), size[1].toInt());   // WXQT_SIZE=1400x1000: the tool window's size for the picture
        }
        if (const auto size = qEnvironmentVariable("WXQT_SIZE").split('x'); opened == nullptr && size.size() == 2) {
            w.resize(size[0].toInt(), size[1].toInt());   // no tool opened: the home screen itself
        }
        if (const auto tab = qEnvironmentVariable("WXQT_TAB"); opened != nullptr && !tab.isEmpty()) {
            for (auto * tabs : opened->findChildren<QTabWidget *>()) {
                tabs->setCurrentIndex(tab.toInt());   // WXQT_TAB=<n>: show that tab of a tabbed tool (Settings)
            }
        }
        if (const auto file = qEnvironmentVariable("WXQT_MORE_PNG"); !file.isEmpty() && opened != nullptr) {   // WXQT_MORE_PNG=<out>: 15 s in, a picture of each More menu of the window as it opens, <out>1.png ...
            QTimer::singleShot(15000, opened, [opened, file] {
                int n = 0;
                for (auto * menu : opened->findChildren<QMenu *>("moreMenu")) {
                    menu->popup(QPoint{0, 0});
                    menu->grab().save(file + QString::number(++n) + ".png");
                    menu->close();
                }
            });
        }
        if (const auto press = qEnvironmentVariable("WXQT_PRESS").split(','); press.size() == 2 && opened != nullptr) {   // WXQT_PRESS=<button text>,<seconds>: that button of the opened window is pressed after a while
            QTimer::singleShot(press[1].toInt() * 1000, opened, [opened, text = press[0]] {
                for (auto * button : opened->findChildren<QPushButton *>()) {
                    if (button->isVisible() && button->text() == text) {
                        button->click();
                        return;
                    }
                }
                std::fprintf(stderr, "no button %s\n", qPrintable(text));
            });
        }
        const auto grab = qEnvironmentVariable("WXQT_GRAB").split(',');
        if (!grab[0].isEmpty()) {
            const auto delay = grab.size() > 1 ? grab[1].toInt() : 8000;
            QTimer::singleShot(delay, &a, [&w, &a, opened, file = grab[0]] {
                (opened != nullptr ? opened->grab() : w.grab()).save(file);
                a.quit();
            });
        }
        // the contact-email question, once the window is up (not in the development screenshot runs, which have nobody to answer)
        if (grab[0].isEmpty() && qEnvironmentVariable("QT_QPA_PLATFORM") != "offscreen") {
            QTimer::singleShot(0, &w, [&w] { ContactPrompt::askIfMissing(&w); });
        }
        return a.exec();
    }
}
