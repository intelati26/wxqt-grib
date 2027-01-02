// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#include "mapkit/MasterMapViewer.h"
#include <array>
#include <QFontMetricsF>
#include <QCheckBox>
#include <QShortcut>
#include <QMenuBar>
#include "ui/AppMode.h"
#include "mapkit/D2dMenus.h"
#include "util/DisplayUnits.h"
#include "mrms/MrmsSectionViewer.h"
#include "models/ModelBar.h"
#include <tuple>
#include <QSlider>
#include <QSignalBlocker>
#include <atomic>
#include <cstdio>
#include <QEvent>
#include <QToolTip>
#include <QMouseEvent>
#include "mapkit/GibsLayer.h"
#include "tropical/PhaseViewer.h"
#include "mapkit/TropicalLayers.h"
#include "mapkit/GlobeAreaPicker.h"
#include "history/HistoryCursor.h"
#include <QTimeZone>
#include <algorithm>
#include <cmath>
#include <sstream>
#include <QContextMenuEvent>
#include <QDateTime>
#include <QDateTimeEdit>
#include <QBuffer>
#include <QInputDialog>
#include <QLineEdit>
#include <QMenu>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QProgressDialog>
#include <QFileDialog>
#include <QMessageBox>
#include <QPageSize>
#include <QPdfWriter>
#include <QHBoxLayout>
#include <QCoreApplication>
#include <QFont>
#include <QStyle>
#include <QPainterPath>
#include "hurricane/Coast.h"
#include "cfs/CfsPlumeViewer.h"
#include "mapkit/ModelChartLayer.h"
#include "ui/ActivityLabel.h"
#include "ui/ExportDialog.h"
#include "mapkit/OfficeAreas.h"
#include "climate/UtilityAcisClimate.h"
#include "gfs/GfsChart.h"
#include "gfs/GfsModels.h"
#include "gfs/GfsRender.h"
#include "models/ModelScreen.h"
#include "climate/TempHistoryViewer.h"
#include "mapkit/ComboChartLayer.h"
#include <QEventLoop>
#include <QApplication>
#include <QFormLayout>
#include <QTimer>
#include <QElapsedTimer>
#include <QWheelEvent>
#include <QMouseEvent>
#include <QApplication>
#include <QFrame>
#include "mapkit/BasemapLayer.h"
#include "mapkit/SpcOutlookLayer.h"
#include "mapkit/GoesHistoryLayer.h"
#include <QGridLayout>
#include <QScrollArea>
#include <QTabWidget>
#include <QToolButton>
#include "mapkit/WorldRender.h"
#include "mapkit/VortexSection.h"
#include "settings/UIPreferences.h"
#include "settings/RadarPreferences.h"
#include "models/ChartPickers.h"
#include "models/ProductPicker.h"
#include "objects/UtilityAnimationExport.h"
#include <QDateTimeEdit>
#include <QFormLayout>
#include <QTemporaryDir>
#include "models/SoundingViewer.h"
#include "settings/Location.h"
#include "objects/FutureVoid.h"
#include "ui/ChartExport.h"
#include "ui/ElidedText.h"
#include "util/Utility.h"
#include "util/UtilityUI.h"
#include "ui/MoreMenu.h"
#include "ui/UiStandards.h"
#include "misc/ForecastPointViewer.h"
#include "views/StarterViewer.h"

namespace {
    // The labels over the time slider (F000 F006 ... as many as fit) with a bar under them: blue where the frame is drawn and ready, grey where it is not yet
    class TimeTicks : public QWidget {
    public:
        explicit TimeTicks(QWidget * parent) : QWidget{parent} { setFixedHeight(24); }
        std::vector<QString> names;
        std::vector<bool> ready;
        int current{0};
        double now{-1.0};   // where the present is along the ticks (a place between two of them), under 0: not on the bar

    protected:
        void paintEvent(QPaintEvent *) override {
            if (names.size() < 2) {
                return;
            }
            QPainter p{this};
            const double margin = 8.0, span = width() - 2 * margin, slot = span / static_cast<double>(names.size() - 1);
            if (ready.size() == names.size()) {
                for (size_t i = 0; i < names.size(); i++) {
                    const double x = margin + slot * static_cast<double>(i);
                    p.fillRect(QRectF{x - std::max(0.5, slot / 2.0 - 0.3), 19.0, std::max(1.0, slot - 0.6), 4.0}, ready[i] ? QColor{"#3b8fd9"} : QColor{128, 128, 128, 60});
                }
            }
            QFont f = font();
            f.setBold(true);
            f.setPointSizeF(f.pointSizeF() * 0.85);
            p.setFont(f);
            int widest = p.fontMetrics().horizontalAdvance("F000");
            for (const auto& n : names) {
                widest = std::max(widest, p.fontMetrics().horizontalAdvance(n));
            }
            const int labelWidth = widest + 14;
            const int every = std::max(1, static_cast<int>(std::ceil(labelWidth / slot)));
            double lastRight = -1e9;
            std::vector<QRectF> written;   // where the names are (the word "now" keeps off them)
            for (size_t i = 0; i < names.size(); i += static_cast<size_t>(every)) {
                const double x = margin + slot * static_cast<double>(i);
                const double left = std::clamp(x - labelWidth / 2.0, 0.0, std::max(0.0, width() - static_cast<double>(labelWidth)));
                if (left < lastRight + 4.0) {
                    continue;
                }
                p.setPen(static_cast<int>(i) == current ? QColor{"#c0392b"} : palette().color(QPalette::WindowText));
                p.drawText(QRectF{left, 0, static_cast<double>(labelWidth), 17.0}, Qt::AlignCenter, names[i]);
                const double textWidth = p.fontMetrics().horizontalAdvance(names[i]);
                written.push_back(QRectF{left + (labelWidth - textWidth) / 2.0 - 2.0, 0.0, textWidth + 4.0, 20.0});
                lastRight = left + labelWidth;
            }
            if (now >= 0.0) {   // the present: what is left of it has happened, what is right of it is forecast
                const double nx = margin + slot * now;
                p.setPen(QPen{QColor{"#2e9e5b"}, 1.5, Qt::DashLine});
                p.drawLine(QPointF{nx, 0.0}, QPointF{nx, 24.0});
                const QRectF word{nx + 3.0, 8.0, 26.0, 12.0};
                const bool onName = std::any_of(written.begin(), written.end(), [&word] (const QRectF& r) { return r.intersects(word); });
                if (std::abs(now - current) > 0.5 && slot * std::abs(now - current) > 40.0 && !onName) {   // (on the frame of now the bar's own line says so, and the word would lie over a name)
                    p.setPen(QColor{"#2e9e5b"});
                    p.drawText(QRectF{nx + 3.0, 8.0, 34.0, 12.0}, Qt::AlignLeft | Qt::AlignVCenter, "now");
                }
            }
            const double x = margin + slot * current;   // the frame on show
            p.setPen(QPen{QColor{"#c0392b"}, 2.0});
            p.drawLine(QPointF{x, 17.0}, QPointF{x, 24.0});
        }
    };
    const int panelWidth = 360;

    // the thin bar between the map and the layer panel: drag it to make the panel wider or narrower (the width is kept, MASTERMAP_PANEL_WIDTH)
    // the bar between the map and the layer panel: drag it to make the panel wider or narrower, click its arrow to put the panel away or bring it back (both are remembered)
    class PanelGrip : public QWidget {
    public:
        PanelGrip(QWidget * parent, QWidget * panel) : QWidget{parent}, target{panel}, arrow{new QToolButton{this}} {
            setFixedWidth(16);
            setStyleSheet("background: rgba(128, 128, 128, 70);");
            arrow->setFixedSize(16, 48);
            arrow->setCursor(Qt::PointingHandCursor);
            arrow->setFocusPolicy(Qt::TabFocus);
            QObject::connect(arrow, &QToolButton::clicked, this, [this] {
                setCollapsed(!collapsed);
                Utility::writePrefInt("MASTERMAP_PANEL_HIDDEN", collapsed ? 1 : 0);
            });
            setCollapsed(Utility::readPrefInt("MASTERMAP_PANEL_HIDDEN", 0) != 0);
        }
    protected:
        void mousePressEvent(QMouseEvent * event) override { from = event->globalPosition().x(); width = target->width(); }
        void mouseMoveEvent(QMouseEvent * event) override {
            if (!collapsed && (event->buttons() & Qt::LeftButton)) {   // (the panel is on the right: moving left makes it wider)
                target->setFixedWidth(std::clamp(width + static_cast<int>(from - event->globalPosition().x()), 260, 900));
            }
        }
        void mouseReleaseEvent(QMouseEvent *) override {
            if (!collapsed) {
                Utility::writePrefInt("MASTERMAP_PANEL_WIDTH", target->width());
            }
        }
        void resizeEvent(QResizeEvent *) override { arrow->move(0, std::max(0, (height() - arrow->height()) / 2)); }
    private:
        void setCollapsed(bool away) {
            collapsed = away;
            target->setVisible(!away);
            arrow->setArrowType(away ? Qt::LeftArrow : Qt::RightArrow);
            arrow->setToolTip(away ? "Show the layer panel" : "Hide the layer panel");
            setCursor(away ? Qt::ArrowCursor : Qt::SplitHCursor);
            setToolTip(away ? "" : "Drag to make the layer panel wider or narrower");
        }
        QWidget * target;
        QToolButton * arrow;
        bool collapsed{false};
        double from{0};
        int width{0};
    };

    vector<string> split(const string& text, char separator) {
        vector<string> parts;
        std::stringstream stream{text};
        string part;
        while (std::getline(stream, part, separator)) {
            if (!part.empty()) {
                parts.push_back(part);
            }
        }
        return parts;
    }
}

// The wind barbs' density as a box (the setting BARB_SPACING): the model bar's, written once (ModelBar::barbDensityBox)
static QComboBox * barbDensityCombo(QWidget * parent) {
    return ModelBar::barbDensityBox(parent, QString{}, nullptr);
}

namespace {
    // development aid: WXQT_MAPTIMES=1 writes to stderr how long each painting of the map took, layer by layer, and when each layer started and stopped loading
    bool timing() {
        static const bool on = qEnvironmentVariable("WXQT_MAPTIMES") == "1";
        return on;
    }
    QElapsedTimer& mapClock() {
        static QElapsedTimer started = [] { QElapsedTimer t; t.start(); return t; }();
        return started;
    }
    std::map<string, double>& paintTimes() {
        static std::map<string, double> times;
        return times;
    }
}


MasterMapViewer::MasterMapViewer(Window * parent, const string& startView)
    : Window{parent}
    , comboView{this, {"Your layers"}}
    , buttonRefresh{this, None, "Refresh layers"}
    , buttonSave{this, None, "Export view..."}
    , buttonPlume{this, None, "Plume..."}
    , buttonOthers{this, None, "Other models..."}
    , buttonViews{this, None, "Views..."}
    , buttonCompare{this, None, "Compare..."}
    , buttonArea{this, None, "Area  \xE2\x96\xBE"}
    , buttonGlobe{this, None, "Globe..."}
    , buttonTemps{this, None, "Temp history...", "Temperature history of the place"}
    , buttonSounding{this, None, "Sounding..."}
    , buttonPhase{this, None, "Phase...", "The cyclone phase space (warm or cold core, symmetric or not) of the swirl nearest the place the pointer was last on the map, in the chart's model (else the GFS): any low, a European windstorm, a medicane, a storm with no name. The centre is found from the model's own pressure and vorticity near the place"}
    , buttonMembers{this, None, "Members graph..."}
    , textStatus{this, "Switch layers on in the tree"}
{
    setAttribute(Qt::WA_DeleteOnClose);
    setTitle("Master map - everything drawn on a map");
    textStatus.setWordWrap(false);
    textStatus.getView()->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);   // (a long line is cut at the window's edge, not made the window wider; its tooltip has it whole)
    textStatus.getView()->setMinimumWidth(1);
    layers = MapCatalog::makeLayers();
    std::stable_sort(layers.begin(), layers.end(), [] (const auto& a, const auto& b) { return a->order() < b->order(); });
    {   // the order and the hidden layers as they were left in the layer manager
        vector<string> kept;
        for (const auto& id : QString::fromStdString(Utility::readPref("MASTERMAP_ORDER", "")).split(',', Qt::SkipEmptyParts)) {
            kept.push_back(id.toStdString());
        }
        applyOrder(kept);
        for (const auto& id : QString::fromStdString(Utility::readPref("MASTERMAP_HIDDEN", "")).split(',', Qt::SkipEmptyParts)) {
            hidden.insert(id.toStdString());
        }
    }

    const auto dimens = UtilityUI::getScreenBounds();
    const int side = std::max(320, std::min(dimens[0] - panelWidth - 40, dimens[1] - 190));
    mapView = std::make_unique<MapView>(this, side);
    mapView->useLayoutSpace();   // (the layout gives the map its size, after the controls)
    auto * map = mapView->map();
    map->dataLayer = [] (QPainter& painter) { painter.fillRect(QRectF{-1.0e6, -1.0e6, 2.0e6, 2.0e6}, QColor{16, 26, 42}); };
    map->topLayer = [this] (QPainter& painter) { paintPanels(painter); };
    // shown through the GPU (Settings): a pan or zoom moves the picture there; where OpenGL cannot be started, drawn as before
    if (Utility::readPref("MM_GPU", "false") == "true" && !map->useOpenGL(true)) {
        std::fprintf(stderr, "master map: OpenGL could not be started, drawn without it\n");
    }
    mapView->onPointer = [this] (const QPointF& at) {
        showHover(at);
        const auto [lat, lon] = mapView->toLatLon(at);
        pointerLat = lat;
        pointerLon = lon;
        havePointer = true;
    };
    mapView->onLeave = [this] { hoverLabel->hide(); };
    // a click on a mark opens what it has (and does not also zoom the map out)
    map->clickHandler = [this] (const QPointF& at) {
        if (const auto id = stackAt(at); !id.empty()) {   // a click on a name of the resource stack hides it, or draws it again
            toggleHiddenLayer(id);
            return true;
        }
        paintPane = mapView->paneAt(at);
        const auto hit = bestHit(mapView->inPane(at));
        paintPane = 0;
        if (hit.valid() && hit.open) {
            hit.open(this);
            return true;
        }
        return false;
    };
    // (installed after the map view's own filter, so that a press on a point or a baseline's end comes here first)
    struct Filter : QObject {
        std::function<bool(QEvent *)> on;
        using QObject::QObject;
        bool eventFilter(QObject *, QEvent * event) override { return on(event); }
    };
    auto * filter = new Filter{this};
    filter->on = [this] (QEvent * event) { return markMouse(event); };
    map->installEventFilter(filter);
    markFilter = filter;
    map->rightClickHandler = [this] (const QPointF& at) {
        if (const auto id = stackAt(at); !id.empty()) {
            stackMenu(id);
            return;
        }
        const auto [lat, lon] = mapView->toLatLon(mapView->inPane(at));
        mapView->pointerPane = mapView->paneAt(at);
        rightAt = at;
        pointMenu(lat, lon > 180.0 ? lon - 360.0 : lon);
    };
    loadPanes();
    mapView->showRegion(20.0, 55.0, -127.0, -65.0);
    hoverLabel = new QLabel{map};
    hoverLabel->setAttribute(Qt::WA_TransparentForMouseEvents);
    UiStandards::hoverPill(hoverLabel);
    hoverLabel->hide();
    workingLabel = new QLabel{map};
    workingLabel->setAttribute(Qt::WA_TransparentForMouseEvents);
    UiStandards::working(workingLabel);
    workingLabel->move(10, 10);
    workingLabel->hide();
    workingTimer.setInterval(500);
    QObject::connect(&workingTimer, &QTimer::timeout, this, [this] { updateWorking(); });
    workingTimer.start();

    // the side panel: the tree, the options of the layer chosen in it
    sidePanel = new QWidget{this};
    sidePanel->setFixedWidth(std::clamp(Utility::readPrefInt("MASTERMAP_PANEL_WIDTH", panelWidth), 260, 900));
    auto * column = new QVBoxLayout{sidePanel};
    column->setContentsMargins(4, 0, 0, 0);
    // the layers that are on, each with its options one click away; the whole tree (every layer there is) is in the "Add layers" window
    auto * activeTitle = new QLabel{"Layer manager (top of the list is drawn on top)", sidePanel};
    activeTitle->setWordWrap(true);
    activeTitle->setStyleSheet("font-weight: bold;");
    column->addWidget(activeTitle);
    activeBox = new QWidget{sidePanel};
    activeLayout = new QVBoxLayout{activeBox};
    activeLayout->setContentsMargins(0, 0, 0, 0);
    activeLayout->setSpacing(2);
    {   // the manager stays in view: when many layers have their options open it scrolls instead of pushing the rest away
        auto * scroll = activeScroll = new QScrollArea{sidePanel};
        scroll->setWidgetResizable(true);
        scroll->setFrameShape(QFrame::NoFrame);
        scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);   // (a control wider than the panel, a slider's end, can be reached: scroll, or drag the panel wider)
        scroll->setWidget(activeBox);
        scroll->setMinimumHeight(60);
        column->addWidget(scroll, 1);   // all the room there is: what is under it stays at the bottom of the window
        ElidedText::install(activeBox);   // long layer names end in "..." instead of making the list scroll sideways
    }
    for (const auto& part : QString::fromStdString(Utility::readPref("MASTERMAP_OPACITY", "")).split(',', Qt::SkipEmptyParts)) {
        if (const auto pair = part.split('='); pair.size() == 2) {
            layerOpacity[pair[0].toStdString()] = pair[1].toInt();
        }
    }
    for (const auto& id : QString::fromStdString(Utility::readPref("MASTERMAP_OPEN_OPTIONS", "")).split(',', Qt::SkipEmptyParts)) {
        expanded.insert(id.toStdString());
    }
    for (const auto& id : QString::fromStdString(Utility::readPref("MASTERMAP_FOLDED", "")).split(',', Qt::SkipEmptyParts)) {
        folded.insert(id.toStdString());
    }
    auto * addButton = UiStandards::button(sidePanel, "Add layers...");
    addButton->setToolTip("Every layer the map has, in a tree: switch any on or off, and set its options");
    QObject::connect(addButton, &QPushButton::clicked, [this] { showAddLayers(); });
    column->addWidget(addButton);
    tree = new QTreeWidget{sidePanel};
    tree->setHeaderHidden(true);
    tree->setIndentation(16);
    tree->setMinimumHeight(340);
    tree->hide();   // lives in the Add layers window
    legendCheck = new QCheckBox{"Show the legend", sidePanel};
    legendCheck->setChecked(Utility::readPref("MASTERMAP_LEGEND", "true") == "true");
    QObject::connect(legendCheck, &QCheckBox::toggled, [this] (bool on) { Utility::writePref("MASTERMAP_LEGEND", on ? "true" : "false"); redraw(); });
    {   // the density of the wind barbs on the model charts, the SAR winds and the exports (the setting BARB_SPACING: the distance between them, percent of normal)
        auto * row = new QWidget{sidePanel};
        auto * rowLayout = new QHBoxLayout{row};
        rowLayout->setContentsMargins(0, 0, 0, 0);
        rowLayout->addWidget(new QLabel{"Wind barbs:", row});
        auto * density = barbDensityCombo(row);
        barbDensityBox = density;
        QObject::connect(density, &QComboBox::currentIndexChanged, [this, density] (int) {
            Utility::writePrefInt("BARB_SPACING", density->currentData().toInt());
            redraw();
        });
        rowLayout->addWidget(density, 1);
        column->addWidget(row);
    }
    noticeLabel = new QLabel{sidePanel};
    noticeLabel->setWordWrap(true);
    UiStandards::notice(noticeLabel);
    noticeLabel->hide();
    column->addWidget(noticeLabel);
    optionsTitle = new QLabel{sidePanel};
    optionsTitle->setStyleSheet("font-weight: bold;");
    optionsTitle->hide();
    optionsBox = new QWidget{sidePanel};
    optionsLayout = new QVBoxLayout{optionsBox};
    optionsLayout->setContentsMargins(0, 0, 0, 0);
    optionsBox->hide();

    std::vector<string> views{"Your layers"};
    for (const auto& preset : MapCatalog::presets()) {
        views.push_back(preset.name);
    }
    comboView.setList(views);
    {   // a view replaces the layers that are on, so the box changes only by a pick from its list: with the keyboard on it, an "s" (a screenshot key with Ctrl+Shift too) chose
        // "Surface observations", and the wheel over it stepped through the views
        class NoWheel : public QObject {
        public:
            using QObject::QObject;
            bool eventFilter(QObject *, QEvent * event) override { return event->type() == QEvent::Wheel; }
        };
        auto * box = comboView.getView();
        box->setFocusPolicy(Qt::NoFocus);
        box->installEventFilter(new NoWheel{box});
    }
    comboView.connect([this] {
        if (building || comboView.getIndex() <= 0) {
            return;
        }
        const auto index = static_cast<size_t>(comboView.getIndex() - 1);
        if (index < MapCatalog::presets().size()) {
            applyPreset(index);
        } else if (const auto kept = savedViews(); index - MapCatalog::presets().size() < kept.size()) {
            applySaved(kept[index - MapCatalog::presets().size()]);
        }
    });
    refreshViewList();
    buttonRefresh.connect([this] {
        for (auto& layer : layers) {
            if (layer->enabled()) {
                layer->refresh(*this);
            }
        }
    });
    buttonSave.connect([this] { exportView(); });
    buttonPlume.getView()->setToolTip("The forecast plume (every member or run, at the same valid times) at the place the pointer was last on the map: the model of the chart on the map (CFS: the nine month runs, GEFS: the members, any other: the GFS runs), or the GEFS. A right click on the map gives the plume, and the NWS forecast, of exactly that place");
    buttonOthers.getView()->setToolTip("The model pages that are not charts of the map: SPC Post (calibrated chances), NSSL CAMs and the picture models kept until they are retired (SPC HRRR, NSSL WRF, WPC GEFS, SPC HREF)");
    buttonOthers.connect([this] {
        QMenu menu{this};
        // the way across: the chart on the map as it is (model, chart, valid time, the part of the world in view) in the Model Viewer
        const ModelChartLayer * chart = nullptr;
        for (const auto& layer : layers) {
            if (layer->enabled() && layer->id() == "model/chart") {
                chart = dynamic_cast<const ModelChartLayer *>(layer.get());
            }
        }
        if (chart != nullptr) {
            auto * across = menu.addAction("This chart in the Model Viewer (" + QString::fromStdString(chart->modelName()) + ")");
            across->setData("@viewer");
            menu.addSeparator();
        }
        for (const auto& source : ModelScreen::sources()) {
            menu.addAction(source.label)->setData(source.id);
        }
        if (const auto * chosen = menu.exec(QCursor::pos())) {
            if (chosen->data().toString() == "@viewer" && chart != nullptr) {
                // the part in view as a square round its middle, in kilometers (the Model Viewer's own kind of area); the run and hour follow the valid time
                const auto middle = mapView->toLatLon(QPointF{mapView->pixelWidth() / 2.0, mapView->pixelHeight() / 2.0});
                const auto west = mapView->toLatLon(QPointF{0.0, mapView->pixelHeight() / 2.0}), east = mapView->toLatLon(QPointF{static_cast<double>(mapView->pixelWidth()), mapView->pixelHeight() / 2.0});
                double degrees = std::fabs(east.second - west.second);
                degrees = degrees > 180.0 ? 360.0 - degrees : degrees;
                const double km = std::clamp(degrees * 111.0 * std::cos(middle.first * 3.14159265358979 / 180.0), 300.0, 5000.0);
                auto selection = chart->selection();
                selection.sector = GfsChart::localId(middle.first, middle.second, std::round(km / 100.0) * 100.0, "the map's view");
                if (backToPicture) {   // inside the model screen: its picture comes back in the map's place
                    backToPicture(selection);
                    return;
                }
                auto * screen = new ModelScreen{this, "NCEP"};
                screen->applySelection(selection);   // (the model, chart and area, the time, the lines, other models, member, deviations and change go with it)
            } else {
                PageLink here;   // with a model chart on the map, the other models open at its time and on the part in view
                if (chart != nullptr) {
                    const auto selection = modelSelection();
                    here = {selection.valid, selection.sector};
                }
                new ModelScreen{this, chosen->data().toString().toStdString(), here};
            }
        }
    });
    buttonViews.getView()->setToolTip("Keep what is on the map as a view of your own: the layers, the part of the world and the model chart (model, chart, lines, variants). Kept views are in the list on the left");
    buttonViews.connect([this] { viewsMenu(); });
    buttonCompare.getView()->setToolTip("A second map beside this one at the same place and time, with the model chart on: set its model, chart or run to another to compare them (the time bars move together)");
    buttonCompare.connect([this] { openCompare(); });
    {   // one button, two ways to choose
        buttonArea.getView()->setToolTip("Move the map to a named area");
        auto * menu = new QMenu{buttonArea.getView()};
        menu->setToolTipsVisible(true);
        auto * list = menu->addAction("From a list...");
        list->setToolTip("A region of the world (the United States and its regions, continents, oceans, the poles), a forecast office or a state, or a square round one of your saved locations");
        connect(list, &QAction::triggered, this, [this] { chooseArea(); });
        auto * turning = menu->addAction("On the globe...");
        turning->setToolTip("The model areas as on MAG: point at a name (or at the globe) to see the area as a rectangle, with the globe turning to it; click to go there");
        connect(turning, &QAction::triggered, this, [this] { showAreaPicker(); });
        buttonArea.getView()->setMenu(menu);
    }
    buttonGlobe.getView()->setToolTip("Every layer on a globe seen from space instead of the flat map, with nothing stretched toward the poles: turn it with the mouse, zoom with the wheel; hover and click work as on the map. The button turns it back into the map");
    buttonGlobe.connect([this] { setGlobe(!globeOn); });
    buttonTemps.getView()->setToolTip("How warm the week, month or year up to a date has been against the same stretch of every year since 1940 (ERA5), at the place the pointer was last on the map: bars by year, the rank, the warmest and coldest years");
    buttonTemps.connect([this] {
        double lat = 0.0, lon = 0.0;
        pointFor(lat, lon);
        new TempHistoryViewer{this, lat, lon > 180.0 ? lon - 360.0 : lon, timePick->dateTime().toUTC().date()};
    });
    buttonSounding.getView()->setToolTip("The sounding at the place the pointer was last on the map for the valid time on the time bar: the column of the chart's own model (GFS, HRRR, IFS ...) read from its pressure levels, or the RRFS sounding when no model chart is on");
    buttonSounding.connect([this] { openPointSounding(); });
    buttonPhase.connect([this] {
        double lat = 0.0, lon = 0.0;
        pointFor(lat, lon);
        lon = lon > 180.0 ? lon - 360.0 : lon;
        const auto * chart = modelLayer();
        string model = chart != nullptr ? chart->modelName() : string{"GFS"};
        const auto available = PhaseViewer::models();
        if (std::find(available.begin(), available.end(), model) == available.end()) {
            model = "GFS";
        }
        char place[40];
        std::snprintf(place, sizeof place, "%.1f%s %.1f%s", std::fabs(lat), lat >= 0 ? "N" : "S", std::fabs(lon), lon >= 0 ? "E" : "W");
        PhaseViewer::pick(this, string{"system near "} + place, lat, lon, model);
    });
    buttonMembers.getView()->setToolTip("REFS charts: each of the 5 members' value at the place the pointer was last on the map over the forecast hours, with the ensemble mean (and the threshold of a probability chart)");
    buttonMembers.connect([this] {
        double lat = 0.0, lon = 0.0;
        pointFor(lat, lon);
        string why;
        const auto * chart = modelLayer();
        if (chart == nullptr || !chart->openMembers(this, lat, lon > 180.0 ? lon - 360.0 : lon, why)) {
            status(chart == nullptr ? "put a REFS chart on the map for the members graph" : why);
        }
    });
    buttonPlume.connect([this] {
        double lat = 0.0, lon = 0.0;
        pointFor(lat, lon);
        openPlume(lat, lon);
    });
    rowTop.addWidget(comboView);
    rowTop.addWidget(buttonArea);
    rowTop.addWidget(buttonGlobe);
    rowTop.addWidget(buttonSounding);
    rowTop.addWidget(buttonSave);
    auto * more = new MoreMenu{this, rowTop.getView(), "MASTERMAP_ALL_CONTROLS"};   // the rest
    rowTop.addWidgetReal(more->button());
    more->section("The map");
    more->add(buttonRefresh.getView());
    more->add(buttonViews.getView());
    more->add(buttonCompare.getView());
    more->add(buttonOthers.getView());
    more->section("At the place last pointed at");
    more->add(buttonPlume.getView());
    more->add(buttonMembers.getView());
    more->add(buttonTemps.getView());
    more->add(buttonPhase.getView());
    for (auto * control : std::initializer_list<QWidget *>{buttonRefresh.getView(), buttonViews.getView(), buttonPlume.getView()}) {
        more->everyday(control);
    }
    {
        auto * check = new QCheckBox{"D2D style (as AWIPS)", this};
        check->setToolTip("As on the AWIPS D2D screen: Models, Surface, Satellite ... menus across the top, the layers listed on the map (click to hide, right click for more) and a scale bar. The keys (arrows step the frames) work either way.");
        check->setChecked(Utility::readPref("MASTERMAP_D2D_MENUS", AppMode::simple() ? "false" : "true") == "true");
        QObject::connect(check, &QCheckBox::toggled, this, [this] (bool on) {
            Utility::writePref("MASTERMAP_D2D_MENUS", on ? "true" : "false");
            if (dataMenus != nullptr) {
                dataMenus->setVisible(on);
            }
            redraw();
        });
        more->add(check);
    }
    rowTop.addStretch();
    // the time bar: shown while a layer with frames is on
    timeRow = new QWidget{this};
    auto * timeOuter = new QVBoxLayout{timeRow};   // the buttons and the time on one row, the slider under its hour labels on the next, the whole width
    timeOuter->setContentsMargins(0, 0, 0, 0);
    timeOuter->setSpacing(0);
    auto * timeLayout = new QHBoxLayout;
    timeLayout->setContentsMargins(0, 0, 0, 0);
    timeOuter->addLayout(timeLayout);
    stepBack = UiStandards::button(timeRow, "<");
    playButton = UiStandards::button(timeRow, "Loop");
    stepForward = UiStandards::button(timeRow, ">");
    rangeButton = UiStandards::button(timeRow, "From-to...");
    rangeButton->setToolTip("Loop from one time to another (UTC): the layers that can read any stretch of their archive (radar, satellite) show the frames between the two times, every few when it is long; a model chart loops through its run from the first time. Clear goes back to the usual loop");
    liveButton = UiStandards::button(timeRow, "Latest");
    timeSlider = new QSlider{Qt::Horizontal, timeRow};
    timeSlider->setMinimum(0);
    timeSlider->setMaximum(0);
    speedCombo = UiStandards::combo(timeRow);
    speedCombo->addItems({"slow", "medium", "fast"});
    speedCombo->setCurrentIndex(std::clamp(Utility::readPrefInt("MASTERMAP_SPEED", 1), 0, 2));
    timeLabel = new QLabel{"live", timeRow};
    timeLabel->setMinimumWidth(180);
    for (auto * button : {stepBack, stepForward}) {
        button->setFixedWidth(34);
    }
    timeLayout->addWidget(stepBack);
    timeLayout->addWidget(playButton);
    timeLayout->addWidget(stepForward);
    hoursButton = UiStandards::button(timeRow, "Hours \xE2\x96\xBE");
    hoursButton->setToolTip("A grid of every hour of the forecast (or every frame) to jump to");
    timeLayout->addWidget(hoursButton);
    QObject::connect(hoursButton, &QPushButton::clicked, [this] { openHours(); });
    timeOwnerBox = UiStandards::combo(timeRow);
    timeOwnerBox->addItem("Time: the model's hours", "model");
    timeOwnerBox->addItem("Time: every frame", "all");
    timeOwnerBox->setToolTip("With a model chart on beside layers that have frames of their own (radar scans, satellite pictures). The model's hours: the bar steps the run's forecast hours, and the other "
                             "layers show their frame at or before each (the list of layers says what each is drawing). Every frame: the bar has every layer's frames, the radar's scans between two "
                             "model hours too.");
    timeOwnerBox->setCurrentIndex(Utility::readPref("MM_MODELBAR_TIME", "model") == "all" ? 1 : 0);
    timeOwnerBox->setVisible(false);
    QObject::connect(timeOwnerBox, &QComboBox::currentIndexChanged, [this] (int) {
        Utility::writePref("MM_MODELBAR_TIME", timeOwnerBox->currentData().toString().toStdString());
        rebuildTicks();
        if (!ticks.empty()) {
            goTo(std::clamp(timeSlider->value(), 0, static_cast<int>(ticks.size()) - 1));
        }
    });
    {   // the slider under its hour labels
        auto * sliderColumn = new QWidget{timeRow};
        auto * columnLayout = new QVBoxLayout{sliderColumn};
        columnLayout->setContentsMargins(0, 0, 0, 0);
        columnLayout->setSpacing(0);
        sliderColumn->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        timeTicks = new TimeTicks{sliderColumn};
        timeTicks->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        timeTicks->setMinimumWidth(200);
        columnLayout->addWidget(timeTicks);
        columnLayout->addWidget(timeSlider);
        timeOuter->addWidget(sliderColumn);
    }
    timeLayout->addWidget(liveButton);
    // a calendar and clock to go to any time (UTC) of the past
    timePick = new QDateTimeEdit{QDateTime::currentDateTimeUtc(), timeRow};
    timePick->setDisplayFormat("yyyy-MM-dd HH:mm 'Z'");
    timePick->setTimeZone(QTimeZone::utc());
    timePick->setCalendarPopup(true);
    timePick->setToolTip("Pick a day and time (UTC) and press Go: the layers with a past (radar, satellite, reports, cones) show it");
    timeGo = UiStandards::button(timeRow, "Go");
    timeGo->setFixedWidth(40);
    auto * dateHolder = new QWidget{timeRow};
    auto * dateLayout = new QHBoxLayout{dateHolder};
    dateLayout->setContentsMargins(0, 0, 0, 0);
    dateLayout->addWidget(timePick);
    dateLayout->addWidget(timeGo);
    auto * timeExtras = new FlowLayout{4};   // under the buttons: what the Time menu puts on view, wrapped to the width
    timeOuter->insertLayout(1, timeExtras);
    timeMore = new MoreMenu{timeRow, timeExtras, "MASTERMAP_TIME_ALL_CONTROLS", "Time"};
    timeMore->add(rangeButton, "Loop from one time to another...", [this] { return rangeButton->text() != "From-to..."; });
    timeMore->add(speedCombo, "Loop speed");
    timeMore->add(timeOwnerBox, "What the bar steps through", [this] { return timeOwnerBox->currentIndex() > 0; });
    timeMore->addTick(dateHolder, "Go to a date and time", "MASTERMAP_SHOW_DATE");
    timeMore->everyday(speedCombo);
    timeMore->everyday(dateHolder);
    timeLayout->addWidget(timeMore->button());
    timeLayout->addSpacing(8);
    timeLayout->addWidget(timeLabel);
    timeRow->hide();
    QObject::connect(timeGo, &QPushButton::clicked, [this] { jumpTo(timePick->dateTime().toUTC()); });
    QObject::connect(stepBack, &QPushButton::clicked, [this] { if (ticks.size() > 1) { playing = false; playTimer.stop(); playButton->setText("Loop"); goTo(std::max(0, timeSlider->value() - 1)); announceTime(); } });
    QObject::connect(stepForward, &QPushButton::clicked, [this] { if (ticks.size() > 1) { playing = false; playTimer.stop(); playButton->setText("Loop"); goTo(std::min(static_cast<int>(ticks.size()) - 1, timeSlider->value() + 1)); announceTime(); } });
    QObject::connect(playButton, &QPushButton::clicked, [this] { togglePlay(); });
    QObject::connect(rangeButton, &QPushButton::clicked, [this] { askRange(); });
    QObject::connect(liveButton, &QPushButton::clicked, [this] { goLive(); });
    QObject::connect(timeSlider, &QSlider::valueChanged, [this] (int value) { if (!settingSlider) { playing = false; playTimer.stop(); playButton->setText("Loop"); goTo(value); announceTime(); } });
    QObject::connect(&HistoryCursor::get(), &HistoryCursor::moved, this, [this] (QObject * origin) { followCursor(origin); });
    QObject::connect(speedCombo, &QComboBox::currentIndexChanged, [this] (int index) {
        Utility::writePrefInt("MASTERMAP_SPEED", index);
        playTimer.setInterval(index == 0 ? 1200 : index == 1 ? 650 : 280);
    });
    playTimer.setInterval(speedCombo->currentIndex() == 0 ? 1200 : speedCombo->currentIndex() == 1 ? 650 : 280);
    QObject::connect(&playTimer, &QTimer::timeout, [this] { advance(); });
    rowMain.addWidgetReal(map, 1, Qt::Alignment{});   // the controls above are laid out first and the map takes what is left
    globeView = new GlobeMapView{this};
    globeView->hide();
    rowMain.addWidgetReal(globeView, 1, Qt::Alignment{});
    auto * grip = new QWidget{this};   // (the grip goes before the panel in the row, and is made after it, so a panel left hidden stays hidden)
    auto * gripLayout = new QVBoxLayout{grip};
    gripLayout->setContentsMargins(0, 0, 0, 0);
    rowMain.addWidgetReal(grip, 0, Qt::Alignment{});
    // two tabs: the analysis's quick buttons, and the whole layer manager
    // under both tabs: the switches for what frames the map (the legend, the background map, the place names)
    auto * panel = new QWidget{this};
    auto * panelColumn = new QVBoxLayout{panel};
    panelColumn->setContentsMargins(0, 0, 0, 0);
    auto * tabs = new QTabWidget{panel};
    tabs->setDocumentMode(true);
    panel->setFixedWidth(sidePanel->width());
    auto * analysisScroll = new QScrollArea{tabs};
    analysisScroll->setWidgetResizable(true);
    analysisScroll->setFrameShape(QFrame::NoFrame);
    analysisBox = new QWidget{analysisScroll};
    new QVBoxLayout{analysisBox};
    analysisScroll->setWidget(analysisBox);
    sidePanel->setMinimumWidth(0);
    sidePanel->setMaximumWidth(QWIDGETSIZE_MAX);
    tabs->addTab(analysisScroll, "Analysis");
    tabs->addTab(sidePanel, "Layers");
    tabs->setCurrentIndex(std::clamp(Utility::readPrefInt("MASTERMAP_TAB", 1), 0, 1));
    QObject::connect(tabs, &QTabWidget::currentChanged, this, [this] (int index) { Utility::writePrefInt("MASTERMAP_TAB", index); refreshAnalysis(); });
    panelColumn->addWidget(tabs, 1);
    {
        auto * switches = new QWidget{panel};
        auto * across = new QHBoxLayout{switches};
        across->setContentsMargins(8, 0, 4, 2);
        const auto layerSwitch = [this, switches] (const QString& label, const string& id) {
            auto * check = new QCheckBox{label, switches};
            if (const auto * layer = layerOf(id)) {
                check->setToolTip(QString::fromStdString(layer->tip()));
            }
            QObject::connect(check, &QCheckBox::clicked, this, [this, id] (bool on) { setLayerOn(id, on); comboView.setIndex(0); });
            return check;
        };
        legendCheck->setText("Legend");
        basemapCheck = layerSwitch("Basemap", "background/tiles");
        placesCheck = layerSwitch("Place names", "background/places");
        across->addWidget(legendCheck);
        across->addWidget(basemapCheck);
        across->addWidget(placesCheck);
        across->addStretch();
        panelColumn->addWidget(switches);
    }
    rowMain.addWidgetReal(panel, 0, Qt::AlignLeft);   // (the whole height: the manager scrolls)
    gripLayout->addWidget(new PanelGrip{grip, panel});
    ElidedText::install(sidePanel);
    makeDataMenus();
    makeD2dKeys();
    box.addWidgetReal(dataMenus, 0, Qt::Alignment{});
    box.addLayout(rowTop);
    box.addWidget(textStatus);
    modelBarRow = new QWidget{this};
    {
        auto * rowLayout = new QVBoxLayout{modelBarRow};
        rowLayout->setContentsMargins(0, 2, 0, 2);
    }
    modelBarRow->setVisible(false);
    box.addWidgetReal(modelBarRow, 0, Qt::Alignment{});
    box.addWidgetReal(timeRow, 0, Qt::Alignment{});
    box.addLayout(rowMain, 1);
    box.addWidgetReal(new ActivityLabel{this});   // the layers and frames download together: what is in flight, and a click for the network list
    box.getAndShow(this);
    if (const auto saved = Utility::readPref("MM_OFFICE", ""); !saved.empty()) {   // the office outlined last time: read in the background (from the disk copy), then drawn
        background([] { string problem; OfficeAreas::all(problem); }, [this, saved] { selectOffice(saved, false); });
    }
    resize(1240, 880);
    buildTree();
    // what was on last time
    building = true;
    restoring = true;
    for (auto id : split(Utility::readPref("MASTERMAP_ON", "obs/airports"), ',')) {
        if (id == "tropical/deepmind") {
            id = "tropical/spaghetti";   // DeepMind's layer became part of the ensemble tracks layer
        }
        setLayerOn(id, true);
        if (auto * item = items.count(id) != 0 ? items[id] : nullptr) {
            item->setCheckState(0, Qt::Checked);
        }
    }
    restoring = false;
    building = false;
    refreshActiveList();
    // development aid (run with QT_QPA_PLATFORM=offscreen, see main.cpp): WXQT_MAPVIEW=<the start of a view's name> picks that view, as the box does
    if (const auto wanted = startView.empty() ? qEnvironmentVariable("WXQT_MAPVIEW").toStdString() : startView; !wanted.empty()) {
        const auto& all = MapCatalog::presets();
        for (size_t i = 0; i < all.size(); i++) {
            if (all[i].name.compare(0, wanted.size(), wanted) == 0) {
                applyPreset(i);
                break;
            }
        }
    }
    updateStatus();
    listTimer.setSingleShot(true);
    QObject::connect(&listTimer, &QTimer::timeout, [this] { refreshActiveList(); });
    timer.setInterval(30000);
    QObject::connect(&timer, &QTimer::timeout, [this] { tick(); });
    timer.start();
    // development aid (with WXQT_MAPTIMES=1): WXQT_MAPPAN=<seconds> drags the map 20 times and turns the wheel 6 times, that long after the start, each followed by a painting
    if (const int after = qEnvironmentVariableIntValue("WXQT_MAPPAN"); after > 0) {
        QTimer::singleShot(after * 1000, this, [this] {
            auto * widget = mapView->map();
            const QPointF middle{widget->width() / 2.0, widget->height() / 2.0};
            const auto send = [widget] (QEvent::Type type, QPointF at, Qt::MouseButton button, Qt::MouseButtons buttons) {
                QMouseEvent event{type, at, widget->mapToGlobal(at), button, buttons, Qt::NoModifier};
                QApplication::sendEvent(widget, &event);
            };
            if (const int turns = qEnvironmentVariableIntValue("WXQT_MAPZOOMONLY"); turns > 0) {   // WXQT_MAPZOOMONLY=<n>: that many turns of the wheel inwards, nothing else
                std::fprintf(stderr, "maptimes %.3f s: wheel\n", mapClock().nsecsElapsed() / 1.0e9);
                for (int i = 0; i < turns; i++) {
                    QWheelEvent wheel{middle, widget->mapToGlobal(middle), {}, {0, 120}, Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false};
                    QApplication::sendEvent(widget, &wheel);
                    widget->repaint();
                }
                return;
            }
            std::fprintf(stderr, "maptimes: dragging\n");
            send(QEvent::MouseButtonPress, middle, Qt::LeftButton, Qt::LeftButton);
            for (int i = 1; i <= 20; i++) {
                QElapsedTimer step;
                step.start();
                send(QEvent::MouseMove, middle + QPointF{i * 8.0, i * 3.0}, Qt::NoButton, Qt::LeftButton);
                const auto moved = step.elapsed();
                widget->repaint();
                std::fprintf(stderr, "maptimes: drag step %lld ms (the move %lld ms)\n", step.elapsed(), moved);
            }
            send(QEvent::MouseButtonRelease, middle + QPointF{160.0, 60.0}, Qt::LeftButton, Qt::NoButton);
            std::fprintf(stderr, "maptimes: wheel\n");
            for (int i = 0; i < 6; i++) {
                QWheelEvent wheel{middle, widget->mapToGlobal(middle), {}, {0, i < 3 ? 120 : -120}, Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false};
                QApplication::sendEvent(widget, &wheel);
                widget->repaint();
            }
            std::fprintf(stderr, "maptimes: done\n");
        });
    }
}

// The layers named take the places they now hold among them, in the order given (bottom first); the others stay where they are.
void MasterMapViewer::applyOrder(const vector<string>& bottomToTop) {
    vector<size_t> places;
    vector<std::unique_ptr<MapLayer>> taken;
    for (size_t i = 0; i < layers.size(); i++) {
        if (std::find(bottomToTop.begin(), bottomToTop.end(), layers[i]->id()) != bottomToTop.end()) {
            places.push_back(i);
            taken.push_back(std::move(layers[i]));
        }
    }
    size_t next = 0;
    for (const auto& id : bottomToTop) {
        for (auto& layer : taken) {
            if (layer && layer->id() == id) {
                layers[places[next++]] = std::move(layer);
                break;
            }
        }
    }
}

// A layer switched on goes where its rank (MapLayer::order: pictures low, then areas, lines, marks) puts it among the ones that are on: under the first of a higher rank, else over the last of its
// own rank or lower. The ones already on stay as they are, moved by hand or not. Base pictures (under the coastlines) and the rest are ranked each among their own.
void MasterMapViewer::placeByDefault(const string& id) {
    const auto from = std::find_if(layers.begin(), layers.end(), [&id] (const auto& layer) { return layer->id() == id; });
    if (from == layers.end()) {
        return;
    }
    auto moved = std::move(*from);
    layers.erase(from);
    const auto peer = [&moved] (const auto& layer) { return layer->enabled() && layer->underCoast() == moved->underCoast(); };
    auto to = std::find_if(layers.begin(), layers.end(), [&] (const auto& layer) { return peer(layer) && layer->order() > moved->order(); });
    if (to == layers.end()) {
        const auto last = std::find_if(layers.rbegin(), layers.rend(), peer);
        to = last == layers.rend() ? std::find_if(layers.begin(), layers.end(), [&moved] (const auto& layer) { return layer->order() > moved->order(); }) : last.base();
    }
    layers.insert(to, std::move(moved));
    saveOrder();
}

void MasterMapViewer::saveOrder() {
    QStringList ids, away;
    for (const auto& layer : layers) {
        ids << QString::fromStdString(layer->id());
    }
    for (const auto& id : hidden) {
        away << QString::fromStdString(id);
    }
    Utility::writePref("MASTERMAP_ORDER", ids.join(',').toStdString());
    Utility::writePref("MASTERMAP_HIDDEN", away.join(',').toStdString());
}

bool MasterMapViewer::drawn(const MapLayer& layer) const {
    if (paintPane != 0) {
        if (const auto found = paneOf.find(layer.id()); found != paneOf.end() && D2dMenus::paneShown(found->second, mapView->panes()) != paintPane) {
            return false;
        }
    }
    return layer.enabled() && hidden.count(layer.id()) == 0;
}

MapLayer * MasterMapViewer::layerOf(const string& id) const {
    for (const auto& layer : layers) {
        if (layer->id() == id) {
            return layer.get();
        }
    }
    return nullptr;
}

void MasterMapViewer::buildTree() {
    building = true;
    std::map<string, QTreeWidgetItem *> groups;
    // the tree follows the order of the paths, not of the painting
    vector<MapLayer *> byPath;
    for (const auto& layer : layers) {
        byPath.push_back(layer.get());
    }
    std::stable_sort(byPath.begin(), byPath.end(), [] (const auto * a, const auto * b) { return a->path() < b->path(); });
    for (auto * layer : byPath) {
        const auto parts = split(layer->path(), '/');
        QTreeWidgetItem * parent = nullptr;
        string key;
        for (size_t i = 0; i + 1 < parts.size(); i++) {
            key += "/" + parts[i];
            auto found = groups.find(key);
            if (found == groups.end()) {
                auto * group = parent == nullptr ? new QTreeWidgetItem{tree} : new QTreeWidgetItem{parent};
                group->setText(0, QString::fromStdString(parts[i]));
                group->setFlags(group->flags() | Qt::ItemIsUserCheckable | Qt::ItemIsAutoTristate);
                group->setCheckState(0, Qt::Unchecked);
                QFont font = group->font(0);
                font.setBold(true);
                group->setFont(0, font);
                group->setExpanded(true);
                found = groups.emplace(key, group).first;
            }
            parent = found->second;
        }
        auto * item = parent == nullptr ? new QTreeWidgetItem{tree} : new QTreeWidgetItem{parent};
        item->setText(0, QString::fromStdString(parts.empty() ? layer->id() : parts.back()));
        item->setToolTip(0, QString::fromStdString(layer->tip()));
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
        item->setCheckState(0, Qt::Unchecked);
        item->setData(0, Qt::UserRole, QString::fromStdString(layer->id()));
        items[layer->id()] = item;
    }
    QObject::connect(tree, &QTreeWidget::itemChanged, [this] (QTreeWidgetItem * item, int) {
        if (building) {
            return;
        }
        const auto id = item->data(0, Qt::UserRole).toString().toStdString();
        if (!id.empty()) {
            const bool on = item->checkState(0) == Qt::Checked;
            setLayerOn(id, on);
            comboView.setIndex(0);
            if (on) {   // the layers last used, newest first (the Layers window lists them)
                QStringList recent{QString::fromStdString(id)};
                for (const auto& old : QString::fromStdString(Utility::readPref("MASTERMAP_RECENT", "")).split(',', Qt::SkipEmptyParts)) {
                    if (old.toStdString() != id && recent.size() < 8) {
                        recent << old;
                    }
                }
                Utility::writePref("MASTERMAP_RECENT", recent.join(',').toStdString());
            }
        }
    });
    QObject::connect(tree, &QTreeWidget::currentItemChanged, [this] (QTreeWidgetItem * item, QTreeWidgetItem *) {
        showOptions(item == nullptr ? nullptr : layerOf(item->data(0, Qt::UserRole).toString().toStdString()));
    });
    building = false;
}

void MasterMapViewer::showOptions(MapLayer * layer) {
    while (auto * item = optionsLayout->takeAt(0)) {
        if (auto * widget = item->widget()) {
            widget->deleteLater();
        }
        delete item;
    }
    optionsTitle->setText(layer == nullptr ? QString{} : QString::fromStdString(layer->path()).section('/', -1) + " - options");
    if (layer != nullptr) {
        if (auto * widget = layer->options(optionsBox, [this, layer] { layer->optionChanged(*this); redraw(); })) {
            optionsLayout->addWidget(widget);
        } else {
            auto * none = new QLabel{"No options for this layer.", optionsBox};
            none->setEnabled(false);
            optionsLayout->addWidget(none);
        }
    }
}

void MasterMapViewer::setLayerOn(const string& id, bool on) {
    auto * layer = layerOf(id);
    if (layer == nullptr || layer->enabled() == on) {
        return;
    }
    if (on) {
        if (!restoring) {   // into the panel being loaded, or all of them
            if (mapView->split() && loadPane != 0) {
                paneOf[id] = loadPane;
            } else {
                paneOf.erase(id);
            }
            savePanes();
        }
        if (!restoring) {   // (at the start the layers come back where they were left)
            placeByDefault(id);
            layer = layerOf(id);
        }
        layer->enable(*this);
        refreshed[id] = std::time(nullptr);
        if (layer->followsTime() && !live) {   // (a map at a time of the past: shown at the bar's time, not the newest)
            showLayerAt(*layer, barTime());
        }
    } else {
        layer->disable();
        if (hidden.erase(id) > 0) {   // switched on again it shows
            saveOrder();
        }
    }
    if (auto found = items.find(id); found != items.end() && (found->second->checkState(0) == Qt::Checked) != on) {   // the tree follows (it may be hidden)
        const bool was = building;
        building = true;
        found->second->setCheckState(0, on ? Qt::Checked : Qt::Unchecked);
        building = was;
    }
    saveState();
    rebuildTicks();
    updateStatus();
    redraw();
    QTimer::singleShot(0, this, [this] { refreshActiveList(); });
}

// The layer manager: the layers that are on, in painting order, each with a check to switch it off, its name and what it has read, and an arrow that opens its options right
// there (they stay open between runs). The rows are made again only when the layers or the open options change; what the layers have read is written into the rows that are there,
// so that a slider being dragged is not taken away from under the hand.
void MasterMapViewer::refreshActiveList() {
    if (activeLayout == nullptr) {
        return;
    }
    updateTimeline();   // (frames become ready while the layers work: the list is looked at every half second after a redraw)
    updateModelBar();
    refreshAnalysis();
    for (const auto& [check, id] : {std::pair{basemapCheck, "background/tiles"}, std::pair{placesCheck, "background/places"}}) {   // (switched on or off elsewhere too)
        if (const auto * layer = layerOf(id); check != nullptr && layer != nullptr) {
            check->setChecked(layer->enabled());
        }
    }
    string signature;
    for (const auto& layer : layers) {
        if (layer->enabled()) {
            signature += layer->id() + (expanded.count(layer->id()) ? "+" : "-") + (folded.count(layer->id()) ? "f" : "") + (hidden.count(layer->id()) ? "h" : "") + ";";
        }
    }
    if (signature == activeSignature) {
        for (const auto& layer : layers) {
            if (const auto found = summaryLabels.find(layer->id()); layer->enabled() && found != summaryLabels.end()) {
                const auto text = layer->summary();
                found->second->setText(QString::fromStdString(text));
                found->second->setVisible(!text.empty());
            }
        }
        updateTimeNotes();
        return;
    }
    activeSignature = signature;
    QTimer::singleShot(0, this, [this] { updateTimeNotes(); });   // (once the rows below are made)
    summaryLabels.clear();
    timeNotes.clear();
    while (auto * item = activeLayout->takeAt(0)) {
        if (auto * widget = item->widget()) {
            if (widget->property("keep").toBool()) {   // an open option panel: kept for the next time
                widget->hide();
                widget->setParent(nullptr);
            } else {
                widget->deleteLater();
            }
        }
        delete item;
    }
    // Some layers have others that go with them: a button each under the main one, and the options of those that are on are listed there instead of as rows of their own. A layer that goes with two
    // (LightningCast: satellite and radar) has its button under both and its options under the first of them that is on.
    struct Group {
        string parent;
        std::vector<std::pair<string, QString>> children;
    };
    static const std::vector<Group> groups{
        {"radar/mrms", {{"winter/ice", "Ice"}, {"radar/mrms-lightning", "Lightning"}, {"radar/mrms-chance", "Ltg %"}, {"satellite/lightningcast", "LightningCast"}, {"radar/mrms-rotation", "Rotation"},
                        {"radar/mrms-hail", "Hail"}, {"radar/mrms-flash", "FLASH"}}},
        {"satellite/goes-history", {{"satellite/lightningcast", "LightningCast"}}},
        {"satellite/goes", {{"satellite/lightningcast", "LightningCast"}}},
        {"severe/spc-outlook", {{"severe/mcd", "Discussions"}, {"severe/storm-reports", "Storm reports"}}},
    };
    const auto homeOf = [this] (const string& child) -> string {
        for (const auto& group : groups) {
            if (const auto * parent = layerOf(group.parent); parent != nullptr && parent->enabled()
                && std::any_of(group.children.begin(), group.children.end(), [&] (const auto& c) { return c.first == child; })) {
                return group.parent;
            }
        }
        return {};
    };
    // a top row and the overlays listed under it move together: the blocks, bottom of the painting first
    vector<vector<string>> blocks;
    for (const auto& layer : layers) {
        if (!layer->enabled() || !homeOf(layer->id()).empty()) {
            continue;
        }
        vector<string> block{layer->id()};
        for (const auto& other : layers) {
            if (other->enabled() && homeOf(other->id()) == layer->id()) {
                block.push_back(other->id());
            }
        }
        blocks.push_back(std::move(block));
    }
    // one layer's rows; nested: an overlay inside MRMS, switched by its button there, so its row is only the arrow and the name
    std::function<void(MapLayer *, const QString&)> addLayer = [&] (MapLayer * layer, const QString& nested) {
        auto * row = new QWidget{activeBox};
        auto * rowLayout = new QHBoxLayout{row};
        rowLayout->setContentsMargins(nested.isEmpty() ? 0 : 18, 0, 0, 0);
        rowLayout->setSpacing(4);
        const string id = layer->id();
        const bool open = expanded.count(id) > 0;
        const bool away = nested.isEmpty() && folded.count(id) > 0;   // the whole layer folded down to its name
        // a click opens or closes what is in one of the two sets, and keeps it
        const auto flip = [this] (std::set<string>& set, const string& pref, const string& key) {
            if (!set.erase(key)) {
                set.insert(key);
            }
            QStringList list;
            for (const auto& e : set) {
                list << QString::fromStdString(e);
            }
            Utility::writePref(pref, list.join(',').toStdString());
            QTimer::singleShot(0, this, [this] { refreshActiveList(); });
        };
        auto * arrow = new QToolButton{row};
        arrow->setArrowType((nested.isEmpty() ? !away : open) ? Qt::DownArrow : Qt::RightArrow);
        arrow->setAutoRaise(true);
        arrow->setToolTip(nested.isEmpty() ? "Fold this layer down to its name, or open it" : "Options of this overlay");
        const bool top = nested.isEmpty();
        QObject::connect(arrow, &QToolButton::clicked, [this, id, top, flip] {
            if (top) {
                flip(folded, "MASTERMAP_FOLDED", id);
            } else {
                flip(expanded, "MASTERMAP_OPEN_OPTIONS", id);
            }
        });
        rowLayout->addWidget(arrow);
        if (nested.isEmpty()) {
            auto * check = new QCheckBox{QString::fromStdString(layer->path()).section('/', -1), row};
            check->setChecked(true);
            check->setMinimumWidth(0);
            check->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
            check->setToolTip(QString::fromStdString(layer->tip()) + "\n(uncheck to switch it off)");
            QObject::connect(check, &QCheckBox::clicked, [this, id] (bool on) { setLayerOn(id, on); comboView.setIndex(0); });
            rowLayout->addWidget(check, 1);
        } else {
            auto * name = new QLabel{nested + " options", row};
            name->setToolTip(QString::fromStdString(layer->tip()));
            rowLayout->addWidget(name, 1);
        }
        const auto small = [row, rowLayout] (const QString& text, const QString& tip) {
            auto * button = new QToolButton{row};
            button->setText(text);
            button->setToolTip(tip);
            button->setAutoRaise(true);
            button->setProperty("whole", true);
            rowLayout->addWidget(button);
            return button;
        };
        const bool unseen = hidden.count(id) > 0;
        auto * eye = small(unseen ? "show" : "hide", unseen ? "Hidden: still on and still updating. Draw it again" : "Take it out of the picture, still on and still updating");
        QObject::connect(eye, &QToolButton::clicked, this, [this, id] { toggleHiddenLayer(id); });
        if (nested.isEmpty()) {
            const auto at = static_cast<size_t>(std::find_if(blocks.begin(), blocks.end(), [&id] (const auto& b) { return b.front() == id; }) - blocks.begin());
            for (const int step : {1, -1}) {   // up the list is later in the painting
                auto * move = small(step > 0 ? QString::fromUtf8("\u25B2") : QString::fromUtf8("\u25BC"), step > 0 ? "Draw it higher (over the layer above in this list)" : "Draw it lower");
                const long other = static_cast<long>(at) + step;
                // a base picture (satellite) is painted under the coastlines, whatever the rest: it moves among its own kind only
                const bool can = other >= 0 && other < static_cast<long>(blocks.size()) && layerOf(blocks[static_cast<size_t>(other)].front())->underCoast() == layer->underCoast();
                move->setEnabled(can);
                if (can) {
                    QObject::connect(move, &QToolButton::clicked, this, [this, blocks, at, other] {
                        auto next = blocks;
                        std::swap(next[at], next[static_cast<size_t>(other)]);
                        vector<string> flat;
                        for (const auto& block : next) {
                            flat.insert(flat.end(), block.begin(), block.end());
                        }
                        applyOrder(flat);
                        saveOrder();
                        redraw();
                        QTimer::singleShot(0, this, [this] { refreshActiveList(); });
                    });
                }
            }
        }
        activeLayout->addWidget(row);
        if (away) {
            return;
        }
        auto * note = new QLabel{QString::fromStdString(layer->summary()), activeBox};
        UiStandards::muted(note);
        note->setStyleSheet("font-size: 9pt; margin-left: 22px;");
        note->setWordWrap(true);
        note->setVisible(!layer->summary().empty());
        activeLayout->addWidget(note);
        summaryLabels[id] = note;
        auto * when = new QLabel{activeBox};   // the time the layer is drawing against the bar's (updateTimeNotes)
        UiStandards::muted(when);
        when->setWordWrap(true);
        when->setVisible(false);
        activeLayout->addWidget(when);
        timeNotes[id] = when;
        if (top) {   // the options have a row of their own under the name
            auto * indentBox = new QWidget{activeBox};
            auto * optionsRow = new QToolButton{indentBox};
            optionsRow->setArrowType(open ? Qt::DownArrow : Qt::RightArrow);
            optionsRow->setText("Options");
            optionsRow->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
            optionsRow->setAutoRaise(true);
            optionsRow->setMinimumWidth(optionsRow->fontMetrics().horizontalAdvance("Options") + 60);   // (not cut by ElidedText)
            QObject::connect(optionsRow, &QToolButton::clicked, [this, id, flip] { flip(expanded, "MASTERMAP_OPEN_OPTIONS", id); });
            auto * indented = new QHBoxLayout{indentBox};
            indented->setContentsMargins(18, 0, 0, 0);
            indented->addWidget(optionsRow);
            indented->addStretch();
            activeLayout->addWidget(indentBox);
        }
        if (open) {
            auto found = inlineOptions.find(id);
            if (found == inlineOptions.end()) {
                auto * holder = new QWidget{activeBox};
                holder->setProperty("keep", true);
                auto * holderLayout = new QVBoxLayout{holder};
                holderLayout->setContentsMargins(10, 0, 0, 6);
                MapLayer * target = layer;
                if (auto * widget = target->options(holder, [this, target] { target->optionChanged(*this); redraw(); QTimer::singleShot(0, this, [this] { refreshActiveList(); }); })) {
                    holderLayout->addWidget(widget);
                } else {
                    auto * none = new QLabel{"No options for this layer.", holder};
                    none->setEnabled(false);
                    holderLayout->addWidget(none);
                }
                if (id != "model/chart") {   // the layer's strength over the others (the model chart has its own, in its options)
                    auto * strength = new QWidget{holder};
                    auto * strengthRow = new QHBoxLayout{strength};
                    strengthRow->setContentsMargins(0, 0, 0, 0);
                    strengthRow->addWidget(new QLabel{"Layer opacity:", strength});
                    auto * slider = new QSlider{Qt::Horizontal, strength};
                    slider->setRange(10, 100);
                    slider->setValue(static_cast<int>(std::lround(opacityOf(id) * 100.0)));
                    slider->setToolTip("How strongly this layer is painted over the ones under it");
                    QObject::connect(slider, &QSlider::valueChanged, this, [this, id] (int value) {
                        layerOpacity[id] = value;
                        QStringList parts;
                        for (const auto& [key, percent] : layerOpacity) {
                            if (percent < 100) {
                                parts << QString::fromStdString(key) + "=" + QString::number(percent);
                            }
                        }
                        Utility::writePref("MASTERMAP_OPACITY", parts.join(',').toStdString());
                        redraw();
                    });
                    strengthRow->addWidget(slider, 1);
                    holderLayout->addWidget(strength);
                }
                for (auto * combo : holder->findChildren<QComboBox *>()) {   // (a long entry is cut in the box, not made the panel wider: the end of the slider under it stays in view)
                    combo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
                    combo->setMinimumContentsLength(10);
                }
                ElidedText::install(holder);
                found = inlineOptions.emplace(id, holder).first;
            }
            activeLayout->addWidget(found->second);
            found->second->show();
        }
        for (const auto& group : groups) {
            if (group.parent != id) {
                continue;
            }
            auto * overlays = new QWidget{activeBox};
            auto * grid = new QGridLayout{overlays};
            grid->setContentsMargins(22, 0, 0, 4);
            grid->setSpacing(3);
            int at = 0;
            for (const auto& [overlay, label] : group.children) {
                auto * other = layerOf(overlay);
                if (other == nullptr) {
                    continue;
                }
                auto * toggle = new QPushButton{label, overlays};
                toggle->setCheckable(true);
                toggle->setChecked(other->enabled());
                toggle->setToolTip(QString::fromStdString(other->tip()));
                const string target = overlay;
                QObject::connect(toggle, &QPushButton::clicked, this, [this, target] (bool on) { setLayerOn(target, on); comboView.setIndex(0); });
                grid->addWidget(toggle, at / 2, at % 2);
                at++;
            }
            activeLayout->addWidget(overlays);
            for (const auto& [overlay, label] : group.children) {
                if (auto * other = layerOf(overlay); other != nullptr && other->enabled() && homeOf(overlay) == id) {
                    addLayer(other, label);
                }
            }
        }
    };
    int shown = 0;
    for (auto block = blocks.rbegin(); block != blocks.rend(); ++block) {   // the top of the list is drawn on top
        shown++;
        addLayer(layerOf(block->front()), {});
    }
    if (shown == 0) {
        auto * none = new QLabel{"Nothing is on: choose a view above, or add layers.", activeBox};
        none->setWordWrap(true);
        none->setEnabled(false);
        activeLayout->addWidget(none);
    }
    activeLayout->addStretch();
}

// A second set of the time bar's controls for the Timing section. They press the main bar's own and copy what it shows, a few times a second, so the two cannot disagree
// (the play button's words, for one, are changed in many places).
QWidget * MasterMapViewer::sideTimeBar(QWidget * parent) {
    auto * box = new QWidget{parent};
    auto * column = new QVBoxLayout{box};
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(3);
    auto * label = new QLabel{box};
    label->setWordWrap(true);
    auto * slider = new QSlider{Qt::Horizontal, box};
    auto * row = new QHBoxLayout;
    row->setSpacing(3);
    auto * back = new QPushButton{"<", box};
    auto * play = new QPushButton{"Loop", box};
    auto * forward = new QPushButton{">", box};
    auto * hours = new QPushButton{"Hours \xE2\x96\xBE", box};
    auto * latest = new QPushButton{"Latest", box};
    for (auto * button : {back, play, forward, hours, latest}) {
        if (button == back || button == forward) {
            button->setFixedWidth(28);
        } else {
            button->setMinimumWidth(button->sizeHint().width() - 12);   // (so that no word is cut in the narrowest panel)
        }
        row->addWidget(button, button == back || button == forward ? 0 : 1);
    }
    column->addWidget(label);
    column->addWidget(slider);
    column->addLayout(row);
    QObject::connect(back, &QPushButton::clicked, stepBack, &QPushButton::click);
    QObject::connect(play, &QPushButton::clicked, playButton, &QPushButton::click);
    QObject::connect(forward, &QPushButton::clicked, stepForward, &QPushButton::click);
    QObject::connect(latest, &QPushButton::clicked, liveButton, &QPushButton::click);
    QObject::connect(hours, &QPushButton::clicked, this, [this, hours] { openHours(hours); });
    QObject::connect(slider, &QSlider::valueChanged, timeSlider, &QSlider::setValue);
    const auto sync = [this, label, slider, back, play, forward, hours, latest] {
        const bool on = !timeRow->isHidden();
        const bool many = on && ticks.size() > 1;
        {
            const QSignalBlocker quiet{slider};
            slider->setMaximum(timeSlider->maximum());
            if (!slider->isSliderDown()) {
                slider->setValue(timeSlider->value());
            }
        }
        slider->setEnabled(many);
        back->setEnabled(many);
        forward->setEnabled(many);
        hours->setEnabled(many);
        play->setEnabled(on);
        latest->setEnabled(on);
        play->setText(playButton->text());
        label->setText(on ? timeLabel->text() : QString{"Choose a chart below for its hours."});
        label->setToolTip(timeLabel->toolTip());
    };
    auto * follow = new QTimer{box};
    QObject::connect(follow, &QTimer::timeout, box, sync);
    follow->start(150);
    sync();
    return box;
}

// The Analysis tab: sections that open and close each on its own. Its buttons switch layers and their choices and nothing else (the area and the time stay, and nothing is switched off that was not pressed).
void MasterMapViewer::refreshAnalysis() {
    if (analysisBox == nullptr) {
        return;
    }
    auto * outlook = static_cast<SpcOutlookLayer *>(layerOf("severe/spc-outlook"));
    auto * goes = static_cast<GoesHistoryLayer *>(layerOf("satellite/goes-history"));
    auto * chart = static_cast<ModelChartLayer *>(layerOf("model/chart"));
    const auto openSections = Utility::readPref("MASTERMAP_ANALYSIS_SECTION", "Outlook");   // comma list
    string signature = openSections;
    for (const auto& layer : layers) {
        signature += layer->enabled() ? ";" + layer->id() : "";
    }
    if (outlook != nullptr) {
        signature += ";" + std::to_string(outlook->chosenDay()) + "," + std::to_string(outlook->chosenProduct());
    }
    if (goes != nullptr) {
        signature += ";" + std::to_string(goes->channel());
    }
    if (chart != nullptr) {
        signature += ";" + chart->modelName() + "," + chart->chartName() + "," + ChartSelection::joinList(chart->selection().overlays);
        signature += ";" + Utility::readPref("MASTERMAP_TIMING_MODEL", "RRFS");
    }
    if (signature == analysisSignature) {
        return;
    }
    analysisSignature = signature;
    auto * column = static_cast<QVBoxLayout *>(analysisBox->layout());
    while (auto * item = column->takeAt(0)) {
        if (auto * widget = item->widget()) {
            widget->hide();
            widget->deleteLater();
        }
        delete item;
    }
    // a row of checkable buttons: label, whether it is down, what a press does
    struct Choice {
        QString label;
        bool down;
        std::function<void()> press;
        bool usable{true};
    };
    QVBoxLayout * body = nullptr;
    const auto buttons = [&] (const std::vector<Choice>& choices, int across) {
        auto * holder = new QWidget;
        auto * grid = new QGridLayout{holder};
        grid->setContentsMargins(0, 0, 0, 0);
        grid->setSpacing(3);
        int at = 0;
        for (const auto& choice : choices) {
            auto * button = new QPushButton{choice.label, holder};
            button->setCheckable(true);
            button->setChecked(choice.down);
            button->setEnabled(choice.usable);
            button->setMinimumWidth(40);   // (four days across fit the narrowest panel: no bar to scroll sideways)
            const auto press = choice.press;
            QObject::connect(button, &QPushButton::clicked, this, [this, press] {
                press();
                comboView.setIndex(0);
                analysisSignature.clear();   // (the buttons show what is, also after a press that changed nothing)
                redraw();
                QTimer::singleShot(0, this, [this] { refreshActiveList(); });
            });
            grid->addWidget(button, at / across, at % across);
            at++;
        }
        body->addWidget(holder);
    };
    const auto on = [this] (const string& id) { const auto * layer = layerOf(id); return layer != nullptr && layer->enabled(); };
    const auto toggle = [this, on] (const QString& label, const string& id) {
        return Choice{label, on(id), [this, on, id] { setLayerOn(id, !on(id)); }};
    };
    const auto sections = QString::fromStdString(openSections).split(',', Qt::SkipEmptyParts);
    // a section: its head with the checkbox for the whole group, and its body when open. Unchecked, every layer of the group that is on goes off and is remembered; checked, those come back
    // (the first of the group when none is remembered)
    const auto open = [&] (const string& name, const QString& title, const vector<string>& group) {
        auto * head = new QToolButton{analysisBox};
        head->setText(title);
        head->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        const bool isOpen = sections.contains(QString::fromStdString(name));
        head->setArrowType(isOpen ? Qt::DownArrow : Qt::RightArrow);
        head->setAutoRaise(true);
        QObject::connect(head, &QToolButton::clicked, this, [this, name, sections] {
            auto next = sections;
            const auto key = QString::fromStdString(name);
            if (!next.removeOne(key)) {
                next << key;
            }
            Utility::writePref("MASTERMAP_ANALYSIS_SECTION", next.join(',').toStdString());
            QTimer::singleShot(0, this, [this] { refreshAnalysis(); });
        });
        auto * headRow = new QWidget{analysisBox};
        auto * across = new QHBoxLayout{headRow};
        across->setContentsMargins(0, 0, 0, 0);
        across->addWidget(head);
        across->addStretch();
        auto * check = new QCheckBox{"on map", headRow};
        check->setChecked(std::any_of(group.begin(), group.end(), on));
        check->setEnabled(!group.empty());
        QObject::connect(check, &QCheckBox::clicked, this, [this, name, group, on] (bool wanted) {
            const auto pref = "MASTERMAP_GROUP_" + name;
            if (wanted) {
                vector<string> back;
                for (const auto& id : QString::fromStdString(Utility::readPref(pref, "")).split(',', Qt::SkipEmptyParts)) {
                    back.push_back(id.toStdString());
                }
                if (back.empty()) {
                    back.push_back(group.front());
                }
                for (const auto& id : back) {
                    setLayerOn(id, true);
                }
            } else {
                QStringList were;
                for (const auto& id : group) {
                    if (on(id)) {
                        were << QString::fromStdString(id);
                        setLayerOn(id, false);
                    }
                }
                Utility::writePref(pref, were.join(',').toStdString());
            }
            comboView.setIndex(0);
            analysisSignature.clear();
            redraw();
            QTimer::singleShot(0, this, [this] { refreshActiveList(); });
        });
        across->addWidget(check);
        column->addWidget(headRow);
        if (!isOpen) {
            return false;
        }
        auto * holder = new QWidget{analysisBox};
        body = new QVBoxLayout{holder};
        body->setContentsMargins(18, 0, 0, 8);
        column->addWidget(holder);
        return true;
    };
    if (open("Outlook", "Outlook", {"severe/spc-outlook"}) && outlook != nullptr) {
        const int day = outlook->chosenDay(), what = outlook->chosenProduct();
        const auto choose = [this, outlook] (int d, int p) {
            setLayerOn(outlook->id(), true);
            outlook->choose(d, p, *this);
        };
        std::vector<Choice> days;
        for (int d = 1; d <= 8; d++) {
            days.push_back({"Day " + QString::number(d), on(outlook->id()) && d == day, [choose, d, what] { choose(d, what); }});
        }
        buttons(days, 4);
        if (day <= 2) {
            std::vector<Choice> kinds;
            int p = 0;
            for (const auto * name : {"Categorical", "Tornado", "Wind", "Hail"}) {
                kinds.push_back({name, on(outlook->id()) && p == what, [choose, day, p] { choose(day, p); }});
                p++;
            }
            buttons(kinds, 2);
        } else if (day == 3) {   // (no hazards apart: the categorical risk, or one chance of any severe weather; a hazard chosen on days 1-2 is kept for them)
            const int chance = what == 0 ? 1 : what;
            buttons({{"Categorical", on(outlook->id()) && what == 0, [choose] { choose(3, 0); }},
                     {"Severe %", on(outlook->id()) && what != 0, [choose, chance] { choose(3, chance); }}}, 2);
        }
    }
    if (open("Satellite", "Satellite", {"satellite/goes-history", "satellite/goes", "satellite/lightningcast"}) && goes != nullptr) {
        std::vector<Choice> channels;
        int c = 0;
        for (const auto * name : {"Infrared", "Visible", "Water vapor"}) {
            const bool down = goes->enabled() && goes->channel() == c;
            channels.push_back({name, down, [this, goes, c, down] {
                if (!down) {
                    goes->setChannel(c, *this);
                }
                setLayerOn(goes->id(), !down);
            }});
            c++;
        }
        buttons(channels, 3);
        buttons({toggle("Full disk", "satellite/goes"), toggle("LightningCast", "satellite/lightningcast")}, 2);
    }
    if (open("MRMS", "MRMS", {"radar/mrms", "radar/mrms-lightning", "radar/mrms-chance", "satellite/lightningcast", "radar/mrms-rotation", "radar/mrms-hail", "radar/mrms-flash"})) {
        buttons({toggle("Lightning", "radar/mrms-lightning"), toggle("Ltg %", "radar/mrms-chance"), toggle("LightningCast", "satellite/lightningcast"),
                 toggle("Rotation", "radar/mrms-rotation"), toggle("Hail", "radar/mrms-hail"), toggle("FLASH", "radar/mrms-flash")}, 2);
    }
    vector<string> current{"obs/airports", "obs/mesonet", "severe/warnings", "severe/mcd"};
    // the chart is one of the analysis maps (SFCOA's, or HRRR's upper-air ones made like them)
    const bool analysisChart = chart != nullptr && (chart->modelName() == "SFCOA" || (chart->modelName() == "HRRR" && chart->chartName().find("_ht_temp_wnd") != string::npos));
    if (analysisChart) {   // the model chart belongs here only while it is the analysis
        current.push_back(chart->id());
    }
    if (open("Current", "Current", current) && chart != nullptr) {
        // an analysis map is lines on a light ground, as the printed ones: shaded relief (or the topographic map, as last chosen here) goes under it, and when it is switched off with its
        // button the background map is again as it was
        auto * ground = static_cast<BasemapLayer *>(layerOf("background/tiles"));
        const bool showing = analysisChart && chart->enabled();
        const auto analysis = [this, chart, ground, showing] (const QString& label, const string& model, const string& id) {
            const bool down = chart->enabled() && chart->modelName() == model && chart->chartName() == id;
            return Choice{label, down, [this, chart, ground, showing, model, id, down] {
                if (down) {
                    setLayerOn(chart->id(), false);
                    const auto before = QString::fromStdString(Utility::readPref("MASTERMAP_ANALYSIS_GROUND_WAS", "")).split(',');
                    if (ground != nullptr && before.size() == 2) {
                        ground->choose(before[1].toInt(), *this);
                        setLayerOn(ground->id(), before[0] == "1");
                    }
                    return;
                }
                if (ground != nullptr) {
                    if (!showing) {
                        Utility::writePref("MASTERMAP_ANALYSIS_GROUND_WAS", string{ground->enabled() ? "1" : "0"} + "," + std::to_string(ground->chosen()));
                    }
                    ground->choose(Utility::readPrefInt("MASTERMAP_ANALYSIS_GROUND", BasemapLayer::shadedRelief), *this);
                    setLayerOn(ground->id(), true);
                }
                ChartSelection chosen;
                chosen.model = model;
                chosen.param = id;
                chart->apply(chosen, *this);
                setLayerOn(chart->id(), true);
            }};
        };
        const auto caption = [&] (const QString& text) {
            auto * label = new QLabel{text, analysisBox};
            UiStandards::muted(label);
            body->addWidget(label);
        };
        caption("Conditions");
        buttons({toggle("Airport stations", "obs/airports"), toggle("Mesonet", "obs/mesonet")}, 2);
        const bool alerts = on("severe/warnings") && on("severe/mcd");   // (one switch: what is out now, and what SPC is watching)
        buttons({{"Warnings, watches, discussions", alerts, [this, alerts] {
            setLayerOn("severe/warnings", !alerts);
            setLayerOn("severe/mcd", !alerts);
        }}}, 1);
        caption("Analysis");
        // (lines only, to lie over the satellite and the radar; the shaded charts are in the chart list)
        buttons({analysis("300 mb (HRRR)", "HRRR", "300_ht_temp_wnd_spc"), analysis("500 mb (HRRR)", "HRRR", "500_ht_temp_wnd_spc"), analysis("850 mb (HRRR)", "HRRR", "850_ht_temp_wnd_spc"), analysis("Surface (SFCOA wind)", "SFCOA", "pmsl_wnd_spc")}, 1);
        if (showing && ground != nullptr) {   // by hand: the other map, or (the one that is down, pressed again) none
            const auto under = [this, ground] (const QString& label, int which) {
                const bool down = ground->enabled() && ground->chosen() == which;
                return Choice{label, down, [this, ground, which, down] {
                    if (!down) {
                        Utility::writePrefInt("MASTERMAP_ANALYSIS_GROUND", which);
                        ground->choose(which, *this);
                    }
                    setLayerOn(ground->id(), !down);
                }};
            };
            caption("Map under it");
            buttons({under("Shaded relief", BasemapLayer::shadedRelief), under("Topographic", BasemapLayer::topographic)}, 2);
        }
    }
    if (open("Soundings", "Soundings", {"obs/upper-air"})) {
        auto * note = new QLabel{"Balloon launch sites: click one on the map for its sounding (00 and 12 UTC).", analysisBox};
        note->setWordWrap(true);
        UiStandards::muted(note);
        body->addWidget(note);
    }
    // the model forecast steps: the same chart layer as the analysis, set to the model chosen here
    const auto timingModel = Utility::readPref("MASTERMAP_TIMING_MODEL", "RRFS");
    vector<string> timing;
    if (chart != nullptr && !analysisChart) {
        timing.push_back(chart->id());
    }
    if (open("Timing", "Timing", timing) && chart != nullptr) {
        struct Step {
            const char * label;
            const char * chart;
            vector<string> overlays;
        };
        const vector<Step> steps{
            {"500 mb winds", "500_wnd_ht", {}},
            {"700 mb winds", "700_wnd_ht", {}},
            {"850 mb winds", "850_wnd_ht", {}},
            {"Turning with height", "mslp_10m_wind", {"barbs_850", "barbs_700", "barbs_500"}},
            {"Surface low, temp, wind", "10m_wnd_2m_temp", {}},
            {"2 m dewpoint", "2m_dewpoint", {}},
            {"Reflectivity", "sim_radar_comp", {}},
        };
        const auto show = [this, chart] (const string& model, const string& id, const vector<string>& overlays) {
            ChartSelection chosen;
            chosen.model = model;
            chosen.param = id;
            chosen.overlays = overlays;
            chart->apply(chosen, *this);
            setLayerOn(chart->id(), true);
        };
        std::vector<Choice> models;
        for (const auto& [name, id] : {std::pair<const char *, const char *>{"RRFS", "RRFS"}, {"WOOF-NAM", "WOOF-NAM-HOSTED"}, {"IFS", "IFS"}}) {
            const string model = id;
            models.push_back({name, timingModel == model, [this, chart, show, steps, model] {
                Utility::writePref("MASTERMAP_TIMING_MODEL", model);
                if (!chart->enabled()) {
                    return;
                }
                const auto overlays = chart->selection().overlays;
                for (const auto& step : steps) {   // the same step in the other model, when it has it
                    if (chart->chartName() == step.chart && overlays == step.overlays && GfsChart::product(step.chart, model) != nullptr) {
                        show(model, step.chart, step.overlays);
                        return;
                    }
                }
            }});
        }
        body->addWidget(sideTimeBar(analysisBox));
        buttons(models, 3);
        std::vector<Choice> choices;
        for (const auto& step : steps) {
            const bool down = chart->enabled() && chart->modelName() == timingModel && chart->chartName() == step.chart && chart->selection().overlays == step.overlays;
            QString label = step.label;
            if (string{step.chart} == "sim_radar_comp" && timingModel == "RRFS") {
                label = "Reflectivity and UH";
            }
            choices.push_back({label, down, [this, chart, show, step, timingModel, down] {
                if (down) {
                    setLayerOn(chart->id(), false);
                    return;
                }
                show(timingModel, step.chart, step.overlays);
            }, GfsChart::product(step.chart, timingModel) != nullptr});
        }
        buttons(choices, 1);
        // composite reflectivity from the RRFS, the ensemble's members or NSSL's MPAS runs: a drop-down that shows the RRFS unless one of the others is on the map
        auto * caption = new QLabel{"Composite reflectivity", analysisBox};
        UiStandards::muted(caption);
        body->addWidget(caption);
        auto * echoes = UiStandards::combo(analysisBox);
        echoes->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        for (const auto& [name, model, id] : {std::tuple{"RRFS", "RRFS", "sim_radar_comp"}, std::tuple{"REFS members", "REFS", "refc_paintball"},
                                              std::tuple{"REFS members and MPAS", "REFS", "refc_paintball_spc"}, std::tuple{"MPAS-HT", "MPAS-HT", "sim_radar_comp"},
                                              std::tuple{"MPAS-RN", "MPAS-RN", "sim_radar_comp"}}) {
            if (GfsChart::product(id, model) != nullptr) {
                echoes->addItem(name, QStringList{model, id});
                if (chart->enabled() && chart->modelName() == model && chart->chartName() == id) {
                    echoes->setCurrentIndex(echoes->count() - 1);
                }
            }
        }
        QObject::connect(echoes, &QComboBox::activated, this, [this, echoes, show] (int index) {   // (activated: also when the RRFS, already named, is picked)
            const auto pick = echoes->itemData(index).toStringList();
            show(pick[0].toStdString(), pick[1].toStdString(), {});
            comboView.setIndex(0);
            analysisSignature.clear();
            redraw();
            QTimer::singleShot(0, this, [this] { refreshActiveList(); });
        });
        body->addWidget(echoes);
        auto * key = new QLabel{"Turning barbs: black 10 m, red 850, green 700, blue 500 mb.", analysisBox};
        key->setWordWrap(true);
        UiStandards::muted(key);
        body->addWidget(key);
        buttons({toggle("MRMS over it", "radar/mrms")}, 1);
        auto * sounding = new QPushButton{"Model sounding", analysisBox};
        sounding->setToolTip("The chart model's sounding where the pointer was last on the map");
        QObject::connect(sounding, &QPushButton::clicked, this, [this] { openPointSounding(); });
        body->addWidget(sounding);
    }
    column->addStretch();
}

// the sounding at the place the pointer was last on the map: the chart model's own column, or the RRFS sounding
void MasterMapViewer::openPointSounding() {
    double lat = 0.0, lon = 0.0;
    pointFor(lat, lon);
    const auto * chart = modelLayer();
    if (chart != nullptr && chart->modelName() != "RRFS") {   // the chart's own model: its column over the point
        string why;
        if (chart->openSounding(this, lat, lon > 180.0 ? lon - 360.0 : lon, why)) {
            return;
        }
        status(why + "; the RRFS sounding instead");
    }
    auto valid = chart != nullptr ? chart->validTime() : QDateTime{};
    if (!valid.isValid()) {
        valid = timePick->dateTime().toUTC();
    }
    new SoundingViewer{this, lon > 180.0 ? lon - 360.0 : lon, lat, valid};
    }

// the options of one layer in a small window of their own, by its gear
void MasterMapViewer::showLayerOptions(MapLayer * layer) {
    if (layer == nullptr) {
        return;
    }
    auto * dialog = new QDialog{this};
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setWindowTitle(QString::fromStdString(layer->path()).section('/', -1) + " - options");
    auto * column = new QVBoxLayout{dialog};
    if (auto * widget = layer->options(dialog, [this, layer] { layer->optionChanged(*this); redraw(); QTimer::singleShot(0, this, [this] { refreshActiveList(); }); })) {
        column->addWidget(widget);
    } else {
        column->addWidget(new QLabel{"No options for this layer.", dialog});
    }
    dialog->setMinimumWidth(280);
    dialog->show();
}

void MasterMapViewer::showAddLayers() {
    if (addDialog == nullptr) {
        addDialog = new QDialog{this};
        addDialog->setWindowTitle("Layers");
        auto * column = new QVBoxLayout{addDialog};
        // a search over every layer's name and group, and the ones last used
        auto * search = new QLineEdit{addDialog};
        search->setPlaceholderText("Search layers (radar, rivers, drought, GOES ...)");
        search->setClearButtonEnabled(true);
        column->addWidget(search);
        auto * recent = UiStandards::combo(addDialog);
        column->addWidget(recent);
        const auto fillRecent = [this, recent] {
            recent->blockSignals(true);
            recent->clear();
            recent->addItem("Last used layers...", "");
            for (const auto& id : QString::fromStdString(Utility::readPref("MASTERMAP_RECENT", "")).split(',', Qt::SkipEmptyParts)) {
                if (const auto * layer = layerOf(id.toStdString())) {
                    auto name = QString::fromStdString(layer->path());
                    recent->addItem(name.replace('/', "  >  "), id);
                }
            }
            recent->blockSignals(false);
        };
        fillRecent();
        QObject::connect(recent, QOverload<int>::of(&QComboBox::activated), addDialog, [this, recent] (int index) {
            const auto id = recent->itemData(index).toString().toStdString();
            if (const auto found = items.find(id); !id.empty() && found != items.end()) {
                found->second->setCheckState(0, Qt::Checked);   // (its handler turns the layer on)
                tree->setCurrentItem(found->second);
                tree->scrollToItem(found->second);
            }
        });
        QObject::connect(addDialog, &QDialog::finished, addDialog, [fillRecent] (int) { fillRecent(); });
        QObject::connect(search, &QLineEdit::textChanged, addDialog, [this] (const QString& text) {
            const auto wanted = text.trimmed().toLower();
            // an item shows when its own text or the text of a group above it has the words, or something below it does
            std::function<bool(QTreeWidgetItem *, bool)> filter = [&] (QTreeWidgetItem * item, bool groupMatches) {
                const bool selfMatches = wanted.isEmpty() || groupMatches || item->text(0).toLower().contains(wanted);
                bool any = false;
                for (int i = 0; i < item->childCount(); i++) {
                    any = filter(item->child(i), selfMatches) || any;
                }
                const bool show = selfMatches || any;
                item->setHidden(!show);
                if (!wanted.isEmpty() && any) {
                    item->setExpanded(true);
                }
                return show;
            };
            for (int i = 0; i < tree->topLevelItemCount(); i++) {
                filter(tree->topLevelItem(i), false);
            }
        });
        column->addWidget(tree, 3);
        column->addWidget(optionsTitle);
        column->addWidget(optionsBox, 1);
        tree->show();
        optionsTitle->show();
        optionsBox->show();
        addDialog->resize(420, 640);
    }
    addDialog->show();
    addDialog->raise();
}

// the layers' option panels go before the layers do (a panel being deleted tells its layer)
double MasterMapViewer::opacityOf(const string& id) const {
    const auto found = layerOpacity.find(id);
    return found == layerOpacity.end() ? 1.0 : std::clamp(found->second, 10, 100) / 100.0;
}

MasterMapViewer::~MasterMapViewer() {
    for (auto& [id, holder] : inlineOptions) {
        delete holder;
    }
    inlineOptions.clear();
}

// A layer that is downloading or drawing something slow says so on the map itself, in the corner, with its own progress text: the first reading of a station analysis or a SAR scene takes a minute
void MasterMapViewer::updateWorking() {
    if (workingLabel == nullptr) {
        return;
    }
    QStringList lines;
    if (timing()) {   // (each half second: when a layer started and stopped loading)
        static std::map<string, double> since;
        static std::map<string, string> said;
        for (const auto& layer : layers) {
            if (layer->enabled() && layer->summary() != said[layer->id()]) {
                said[layer->id()] = layer->summary();
                std::fprintf(stderr, "maptimes %.1f s: %s says: %s\n", mapClock().elapsed() / 1000.0, layer->id().c_str(), layer->summary().substr(0, 100).c_str());
            }
            const bool busy = layer->enabled() && layer->working();
            const double now = mapClock().elapsed() / 1000.0;
            if (busy && since.count(layer->id()) == 0) {
                since[layer->id()] = now;
                std::fprintf(stderr, "maptimes %.1f s: %s loading\n", now, layer->id().c_str());
            } else if (!busy && since.count(layer->id()) != 0) {
                std::fprintf(stderr, "maptimes %.1f s: %s done after %.1f s\n", now, layer->id().c_str(), now - since[layer->id()]);
                since.erase(layer->id());
            }
        }
    }
    for (const auto& layer : layers) {
        if (layer->enabled() && layer->working()) {
            auto text = QString::fromStdString(layer->summary());
            if (text.isEmpty()) {
                text = "loading";
            }
            auto name = QString::fromStdString(layer->path()).section('/', -1);
            name = name.left(name.indexOf(" (") < 0 ? name.size() : name.indexOf(" ("));
            lines << name + ":  " + text.left(120);
        }
    }
    if (lines.isEmpty()) {
        workingLabel->hide();
        return;
    }
    workingTick++;
    workingLabel->setText(QString::fromUtf8("\u23F3 Working ") + QString(1 + workingTick % 3, QChar{'.'}) + "\n" + lines.join('\n'));
    workingLabel->adjustSize();
    workingLabel->show();
    workingLabel->raise();
    placeWorking();
}

// the Working box under the time lines of the top left corner (the chart's run and hour), not over them; the pointer's card under both
void MasterMapViewer::placeWorking() {
    if (workingLabel != nullptr) {
        workingLabel->move(10, stampBottom > 0 ? stampBottom + 4 : 10);
    }
    placeHover();
}

// the pointer's card goes under the Working box while that is up, not over it
void MasterMapViewer::placeHover() {
    if (hoverLabel != nullptr) {
        const bool below = workingLabel != nullptr && !workingLabel->isHidden();
        hoverLabel->move(12, below ? workingLabel->geometry().bottom() + 6 : stampBottom > 0 ? stampBottom + 4 : 12);
    }
}

void MasterMapViewer::updateTimeline() {
    auto * strip = static_cast<TimeTicks *>(timeTicks);
    if (strip == nullptr) {
        return;
    }
    strip->setVisible(ticks.size() > 1);
    if (ticks.size() < 2) {
        return;
    }
    const bool forecasts = (forecastsOnly() || modelOwnsTime()) && !stepsRuns();   // (runs are marked by their own times)
    // a time is ready when every layer that draws frames (a model chart) and has that time has drawn it: one layer's frames do not make the picture (a chart just changed has none yet)
    std::map<long, std::pair<int, int>> count;   // time -> such layers that have it, those that have drawn it
    std::set<long> ready;
    for (const auto& layer : layers) {
        if (layer->enabled() && layer->timeAware()) {
            if (layer->tracksReady()) {
                for (const long t : layer->times()) {
                    count[t].first++;
                }
                for (const long t : layer->readyTimes()) {
                    count[t].second++;
                }
            } else {
                for (const long t : layer->readyTimes()) {   // (a layer of read frames: its own say)
                    ready.insert(t);
                }
            }
        }
    }
    for (const auto& [t, c] : count) {
        if (c.second >= c.first) {
            ready.insert(t);
        }
        if (c.second < c.first) {
            ready.erase(t);
        }
    }
    strip->names.clear();
    strip->ready.clear();
    const long gap = ticks[1] - ticks[0];
    const char * format = gap >= 20L * 86400 ? "MMM yyyy" : gap >= 20L * 3600 ? "MMM d" : "dd HH'Z'";   // monthly frames by month, daily by day, the rest by day and hour
    for (const long t : ticks) {
        strip->names.push_back(forecasts ? QString{"F%1"}.arg((t - ticks.front()) / 3600, 3, 10, QChar{'0'}) : QDateTime::fromSecsSinceEpoch(t, QTimeZone::utc()).toString(format));
        strip->ready.push_back(ready.count(t) > 0);
    }
    strip->current = std::clamp(timeSlider->value(), 0, static_cast<int>(ticks.size()) - 1);
    strip->now = -1.0;
    if (const long present = QDateTime::currentSecsSinceEpoch(); present > ticks.front() && present < ticks.back()) {
        const auto after = std::upper_bound(ticks.begin(), ticks.end(), present);
        const size_t i = static_cast<size_t>(after - ticks.begin()) - 1;
        strip->now = static_cast<double>(i) + static_cast<double>(present - ticks[i]) / static_cast<double>(std::max(1L, ticks[i + 1] - ticks[i]));
    }
    strip->update();
}

// a grid of every frame on the bar: the forecast hours (F000 ...) when only model charts are on, else the times
void MasterMapViewer::openHours(QWidget * under) {
    if (ticks.size() < 2) {
        return;
    }
    const bool forecasts = (forecastsOnly() || modelOwnsTime()) && !stepsRuns();   // (runs are marked by their own times)
    auto * popup = new QFrame{this, Qt::Popup};
    popup->setAttribute(Qt::WA_DeleteOnClose);
    popup->setFrameShape(QFrame::StyledPanel);
    auto * grid = new QGridLayout{popup};
    grid->setSpacing(3);
    const int columns = ticks.size() > 80 ? 12 : 8;
    for (size_t i = 0; i < ticks.size(); i++) {
        const auto label = forecasts ? QString{"F%1"}.arg((ticks[i] - ticks.front()) / 3600, 3, 10, QChar{'0'})
                                     : QDateTime::fromSecsSinceEpoch(ticks[i], QTimeZone::utc()).toString("dd HH'Z'");
        auto * b = new QPushButton{label, popup};
        b->setCheckable(true);
        b->setChecked(static_cast<int>(i) == timeSlider->value());
        b->setMinimumWidth(52);
        QObject::connect(b, &QPushButton::clicked, popup, [this, popup, i] {
            playing = false;
            playTimer.stop();
            playButton->setText("Loop");
            goTo(static_cast<int>(i));
            announceTime();
            popup->close();
        });
        grid->addWidget(b, static_cast<int>(i) / columns, static_cast<int>(i) % columns);
    }
    const auto * anchor = under != nullptr ? under : hoursButton;
    popup->move(anchor->mapToGlobal(QPoint{0, anchor->height()}));
    popup->show();
}

bool MasterMapViewer::stepsRuns() const {
    return std::any_of(layers.begin(), layers.end(), [] (const auto& layer) { return layer->enabled() && layer->stepsRuns(); });
}

// only forecasts on the bar (the model charts): "latest" is the first hour of the run, not the last tick
bool MasterMapViewer::forecastsOnly() const {
    bool any = false;
    for (const auto& layer : layers) {
        if (layer->enabled() && layer->timeAware()) {
            if (!layer->forecast()) {
                return false;
            }
            any = true;
        }
    }
    return any;
}

// The model bar: while the model chart layer is on, its choices (model, chart, change, colors, other models, run, member) are a row across the top, as the Model Viewer has them, and the
// layer's panel in the manager keeps only what is the layer's own. Off with the layer.
void MasterMapViewer::updateModelBar() {
    if (modelBarRow == nullptr) {
        return;
    }
    auto * chart = modelLayer();
    if (chart != nullptr && modelBar == nullptr) {
        modelBar = chart->bar(modelBarRow, [this, chart] { chart->optionChanged(*this); redraw(); QTimer::singleShot(0, this, [this] { refreshActiveList(); }); });
        modelBarRow->layout()->addWidget(modelBar);
        chart->setBarOnScreen(true);
        modelBarRow->setVisible(true);
    } else if (chart == nullptr && modelBar != nullptr) {
        modelBar->deleteLater();
        modelBar = nullptr;
        modelBarRow->setVisible(false);
        if (auto * layer = dynamic_cast<ModelChartLayer *>(layerOf("model/chart"))) {
            layer->setBarOnScreen(false);
        }
    }
}

bool MasterMapViewer::modelOwnsTime() const {
    const auto * chart = modelLayer();
    return chart != nullptr && chart->timeAware() && (timeOwnerBox == nullptr || timeOwnerBox->currentIndex() == 0);
}

bool MasterMapViewer::mixedTimes() const {
    bool forecasts = false, observed = false;
    for (const auto& layer : layers) {
        if (layer->enabled() && layer->timeAware()) {
            (layer->forecast() ? forecasts : observed) = true;
        }
    }
    return forecasts && observed;
}

int MasterMapViewer::liveIndex() const {
    for (const auto& layer : layers) {
        if (layer->enabled() && layer->stepsRuns()) {   // latest is the newest run
            return std::max(0, static_cast<int>(ticks.size()) - 1);
        }
    }
    if (ticks.empty() || forecastsOnly()) {
        return 0;
    }
    if (!mixedTimes()) {
        return static_cast<int>(ticks.size()) - 1;
    }
    // forecasts beside observations: the last tick is days ahead, and nothing observed is there. "Latest" is the frame of now
    const auto after = std::upper_bound(ticks.begin(), ticks.end(), static_cast<long>(QDateTime::currentSecsSinceEpoch()));
    return std::max(0, static_cast<int>(after - ticks.begin()) - 1);
}

long MasterMapViewer::barTime() const {
    const int index = timeSlider != nullptr ? timeSlider->value() : -1;
    return index >= 0 && static_cast<size_t>(index) < ticks.size() ? ticks[static_cast<size_t>(index)] : 0;
}

void MasterMapViewer::showLayerAt(MapLayer& layer, long barSeconds) {
    if (!live) {
        layer.showTime(barSeconds, *this);
    } else if (layer.forecast() && mixedTimes() && !ticks.empty()) {   // (a forecast's own "latest" is its first hour: beside the radar it is the hour of now that goes with it)
        layer.showTime(ticks[static_cast<size_t>(liveIndex())], *this);
    } else {
        layer.showTime(0, *this);
    }
}

// The time a layer is drawing against the time the bar is on. A layer shows its frame at or just before the bar's time, so one whose frames stop earlier (the radar under a forecast hour of
// tomorrow) holds its last and says how far behind it is; one with no frames in time is not on the bar at all and shows what is newest.
QString MasterMapViewer::timeNoteOf(const MapLayer& layer, bool& behind) const {
    behind = false;
    const auto clock = [] (long t) { return QDateTime::fromSecsSinceEpoch(t, QTimeZone::utc()).toString("ddd HH:mm'Z'"); };
    const auto span = [] (long seconds) {
        return seconds >= 2 * 86400 ? QString::number(seconds / 86400) + " days" : seconds >= 5400 ? QString::number(std::lround(seconds / 3600.0)) + " h" : QString::number(std::max(1L, seconds / 60)) + " min";
    };
    if (layer.followsTime()) {
        return {};
    }
    if (!layer.timeAware()) {
        return ticks.size() > 1 ? QString{"not on the time bar: shows its newest"} : QString{};
    }
    const auto times = layer.times();
    const long bar = barTime();
    if (times.empty() || bar == 0) {
        return times.empty() ? QString{"no frames yet"} : QString{};
    }
    if (live && !(layer.forecast() && mixedTimes())) {
        return layer.forecast() ? QString{"first hour of the run, "} + clock(times.front()) : QString{"newest frame, "} + clock(times.back());
    }
    const auto after = std::upper_bound(times.begin(), times.end(), bar);
    if (after == times.begin()) {
        behind = true;
        return "nothing this early: its first frame is " + clock(times.front()) + ", " + span(times.front() - bar) + " after the bar";
    }
    const long shown = *(after - 1);
    long step = 0;   // how far apart its frames are about there: a frame is "the bar's" within that
    if (times.size() > 1) {
        const size_t i = static_cast<size_t>(after - times.begin()) - 1;
        step = i + 1 < times.size() ? times[i + 1] - times[i] : times[i] - times[i - 1];
    }
    const QString hour = layer.forecast() && !layer.stepsRuns() ? QString{"F%1, "}.arg((shown - times.front()) / 3600, 3, 10, QChar{'0'}) : QString{};
    if (bar - shown <= std::max(step, 60L) && !(after == times.end() && bar - shown > 0 && bar - shown >= step && step > 0)) {
        return hour + clock(shown) + (bar == shown ? "" : "  (the frame for the bar's time)");
    }
    behind = true;
    return hour + "holding " + clock(shown) + ", " + span(bar - shown) + " before the bar (it has nothing later)";
}

void MasterMapViewer::updateTimeNotes() {
    for (const auto& layer : layers) {
        const auto found = timeNotes.find(layer->id());
        if (found == timeNotes.end() || !layer->enabled()) {
            continue;
        }
        bool behind = false;
        const auto text = timeNoteOf(*layer, behind);
        found->second->setText((behind ? QString::fromUtf8("\xE2\x9A\xA0 ") : QString{}) + text);
        found->second->setStyleSheet(QString{"font-size: 9pt; margin-left: 22px;"} + (behind ? " color: #c77700;" : ""));
        found->second->setVisible(!text.isEmpty());
    }
}

// the bar's own line: the time it is on and what kind of time that is (the layers' own times are under each of them in the list)
void MasterMapViewer::setBarLabel() {
    const long bar = barTime();
    if (bar == 0 || ticks.size() < 2) {
        string text = live ? "latest" : "";
        for (const auto& layer : layers) {
            if (layer->enabled() && layer->timeAware() && !layer->timeText().empty()) {
                text = layer->timeText() + (live ? "  (latest)" : "");
                break;
            }
        }
        timeLabel->setText(QString::fromStdString(text));
        timeLabel->setToolTip({});
        return;
    }
    for (const auto& layer : layers) {
        if (layer->enabled() && layer->stepsRuns()) {   // runs, not hours: the layer says which
            timeLabel->setText(QString::fromStdString(layer->timeText()));
            timeLabel->setToolTip("The bar steps through runs of the model");
            updateTimeNotes();
            return;
        }
    }
    const long present = QDateTime::currentSecsSinceEpoch();
    const bool mixed = mixedTimes(), forecasts = forecastsOnly();
    QString text = QDateTime::fromSecsSinceEpoch(bar, QTimeZone::utc()).toString("ddd d MMM HH:mm'Z'");
    if (forecasts) {
        text += QString{"  F%1"}.arg((bar - ticks.front()) / 3600, 3, 10, QChar{'0'});
    } else if (mixed) {
        text += bar > present + 900 ? "  forecast (ahead of now)" : "  observed";
    }
    if (live) {
        text += !mixed ? "  (latest)" : bar <= present + 900 ? "  (now)" : "";   // (with nothing observed yet the first forecast frame is on show: that is not now)
    }
    timeLabel->setText(text);
    timeLabel->setToolTip(mixed ? "Forecasts and observed layers are on together. Left of the green \"now\" mark every layer has frames; right of it only the forecasts move, and the observed layers hold "
                                  "their newest (the list of layers says how far behind the bar each is). Latest is the frame of now."
                                : forecasts ? "Only forecasts are on: the bar is the hours of the run, and Latest is its first hour."
                                            : "Only observed layers are on: the bar is their frames, and Latest is the newest.");
    updateTimeNotes();
}

// the frames of every layer that has them, in one list for the bar; the bar is shown only while there is such a layer
void MasterMapViewer::rebuildTicks() {
    std::set<long> all;
    bool any = false;
    int withFrames = 0;
    // with the model bar up the bar is the run's hours (the rule of the model bar: it owns the time, the others follow the valid time), unless every frame is asked for
    const MapLayer * owner = modelOwnsTime() ? modelLayer() : nullptr;
    if (owner != nullptr && owner->times().empty()) {   // (its run is not known yet: the others' frames meanwhile)
        owner = nullptr;
    }
    for (const auto& layer : layers) {
        if (layer->enabled() && layer->timeAware()) {
            any = true;
            withFrames++;
            if (owner != nullptr && layer.get() != owner) {
                continue;
            }
            for (const long t : layer->times()) {
                all.insert(t);
            }
        }
    }
    timeRow->setVisible(any);
    if (timeOwnerBox != nullptr) {
        timeOwnerBox->setVisible(modelLayer() != nullptr && withFrames > 1);
    }
    {   // the members graph is for the REFS charts
        const auto * chart = modelLayer();
        buttonMembers.getView()->setVisible(chart != nullptr && chart->modelName() == "REFS");
    }
    const long keep = !live && wantedTime != 0 ? wantedTime : (!live && timeSlider->value() >= 0 && static_cast<size_t>(timeSlider->value()) < ticks.size() ? ticks[static_cast<size_t>(timeSlider->value())] : 0);
    ticks.assign(all.begin(), all.end());
    settingSlider = true;
    timeSlider->setMaximum(std::max(0, static_cast<int>(ticks.size()) - 1));
    timeSlider->setEnabled(ticks.size() > 1);
    hoursButton->setVisible(ticks.size() > 1);
    int index = liveIndex();
    if (!live && keep != 0) {
        const auto found = std::lower_bound(ticks.begin(), ticks.end(), keep);
        index = found == ticks.end() ? static_cast<int>(ticks.size()) - 1 : static_cast<int>(found - ticks.begin());
    }
    timeSlider->setValue(std::max(0, index));
    settingSlider = false;
    if (playWhenReady && ticks.size() > 1) {
        playWhenReady = false;
        playing = true;
        playButton->setText("Stop");
        playTimer.start();
    }
    setBarLabel();
    if (ticks.size() > 1) {
        extra.clear();   // the "loading the frames" note
        if (!playing && playButton->text() == "Loading...") {
            playButton->setText("Loop");
        }
    }
    updateTimeline();
    updateStatus();
    redraw();
}

void MasterMapViewer::jumpTo(const QDateTime& utc) {
    loopFrom = loopTo = 0;
    rangeButton->setText("From-to...");
    timeMore->refresh();
    following = true;
    live = false;
    playing = false;
    playTimer.stop();
    playButton->setText("Loop");
    for (const auto& layer : layers) {
        if (layer->enabled()) {
            layer->setAsOf(utc, *this);
        }
    }
    rebuildTicks();
    const long seconds = static_cast<long>(utc.toSecsSinceEpoch());
    int index = 0;
    for (size_t i = 0; i < ticks.size(); i++) {
        if (ticks[i] <= seconds) {
            index = static_cast<int>(i);
        }
    }
    live = false;
    goTo(index);
    live = false;
    extra = "as of " + utc.toString("yyyy-MM-dd HH:mm").toStdString() + "Z";
    updateStatus();
    setTitle("Master map - " + extra);
    HistoryCursor::get().setTime(utc, this);
}

void MasterMapViewer::goLive() {
    wantedTime = 0;
    loopFrom = loopTo = 0;
    rangeButton->setText("From-to...");
    timeMore->refresh();
    live = true;
    playing = false;
    playTimer.stop();
    playButton->setText("Loop");
    for (auto& layer : layers) {
        if (layer->enabled() && (layer->timeAware() || layer->followsTime())) {
            showLayerAt(*layer, 0);
        }
    }
    rebuildTicks();
}

void MasterMapViewer::goTo(int index) {
    if (ticks.empty() || index < 0 || static_cast<size_t>(index) >= ticks.size()) {
        return;
    }
    live = index == liveIndex() && !playing;
    const long t = ticks[static_cast<size_t>(index)];
    wantedTime = t;   // (a chart changed under the bar keeps this hour)
    for (auto& layer : layers) {
        if (layer->enabled() && (layer->timeAware() || layer->followsTime())) {
            showLayerAt(*layer, t);
        }
    }
    settingSlider = true;
    timeSlider->setValue(index);
    settingSlider = false;
    setBarLabel();
    if (timePick != nullptr && !live) {
        timePick->setDateTime(QDateTime::fromSecsSinceEpoch(ticks[static_cast<size_t>(index)], QTimeZone::utc()));
    }
    updateTimeline();
    updateStatus();
    redraw();
}

// the first and last frame of the loop: all of them, or those between the two times asked for
void MasterMapViewer::loopBounds(int& first, int& last) const {
    if (loopFrom == 0 || ticks.empty()) {
        return;
    }
    const auto from = std::lower_bound(ticks.begin(), ticks.end(), loopFrom);
    const auto to = std::upper_bound(ticks.begin(), ticks.end(), loopTo);
    if (from != ticks.end() && to > from) {
        first = static_cast<int>(from - ticks.begin());
        last = static_cast<int>(to - ticks.begin()) - 1;
    }
}

void MasterMapViewer::askRange() {
    QDialog dialog{this};
    dialog.setWindowTitle("Loop from time to time");
    auto * column = new QVBoxLayout{&dialog};
    column->addWidget(new QLabel{"Loop the frames from one time to another (UTC). Radar and satellite read the whole stretch (every few frames when it is long); a model chart loops from the first time through its run.", &dialog});
    auto * from = new QDateTimeEdit{&dialog};
    auto * to = new QDateTimeEdit{&dialog};
    for (auto * edit : {from, to}) {
        edit->setDisplayFormat("yyyy-MM-dd HH:mm 'Z'");
        edit->setTimeZone(QTimeZone::utc());
        edit->setCalendarPopup(true);
    }
    const auto now = timePick->dateTime().toUTC();
    from->setDateTime(loopFrom != 0 ? QDateTime::fromSecsSinceEpoch(loopFrom, QTimeZone::utc()) : now.addSecs(-3 * 3600));
    to->setDateTime(loopTo != 0 ? QDateTime::fromSecsSinceEpoch(loopTo, QTimeZone::utc()) : now);
    auto * row1 = new QHBoxLayout;
    row1->addWidget(new QLabel{"From:", &dialog});
    row1->addWidget(from, 1);
    auto * row2 = new QHBoxLayout;
    row2->addWidget(new QLabel{"To:", &dialog});
    row2->addWidget(to, 1);
    column->addLayout(row1);
    column->addLayout(row2);
    auto * buttons = new QHBoxLayout;
    auto * go = UiStandards::button(&dialog, "Loop these times");
    auto * clear = UiStandards::button(&dialog, "Clear");
    auto * cancel = UiStandards::button(&dialog, "Cancel");
    buttons->addWidget(go);
    buttons->addWidget(clear);
    buttons->addWidget(cancel);
    column->addLayout(buttons);
    QObject::connect(go, &QPushButton::clicked, &dialog, &QDialog::accept);
    QObject::connect(cancel, &QPushButton::clicked, &dialog, &QDialog::reject);
    QObject::connect(clear, &QPushButton::clicked, &dialog, [&dialog] { dialog.done(2); });
    const int result = dialog.exec();
    if (result == 2) {
        clearRange();
    } else if (result == QDialog::Accepted) {
        auto a = from->dateTime().toUTC(), b = to->dateTime().toUTC();
        if (b < a) {
            std::swap(a, b);
        }
        applyRange(a, b);
    }
}

void MasterMapViewer::clearRange() {
    loopFrom = loopTo = 0;
    rangeButton->setText("From-to...");
    timeMore->refresh();
    jumpTo(timePick->dateTime().toUTC());
}

void MasterMapViewer::applyRange(const QDateTime& from, const QDateTime& to) {
    following = true;
    live = false;
    playing = false;
    playWhenReady = false;
    playTimer.stop();
    playButton->setText("Loop");
    for (const auto& layer : layers) {
        if (layer->enabled()) {
            layer->setRange(from, to, *this);
        }
    }
    loopFrom = static_cast<long>(from.toSecsSinceEpoch());
    loopTo = static_cast<long>(to.toSecsSinceEpoch());
    rangeButton->setText(from.toString("MM-dd HH") + "Z to " + to.toString("MM-dd HH") + "Z");
    timeMore->refresh();   // (the loop's times stand under the bar while it is on)
    rebuildTicks();
    int first = 0, last = static_cast<int>(ticks.size()) - 1;
    loopBounds(first, last);
    live = false;
    goTo(first);
    live = false;
    extra = "loop " + from.toString("yyyy-MM-dd HH:mm").toStdString() + "Z to " + to.toString("yyyy-MM-dd HH:mm").toStdString() + "Z";
    updateStatus();
    setTitle("Master map - " + extra);
    for (auto& layer : layers) {   // the frames of the stretch are read now, and the loop starts when they are there
        if (layer->enabled() && layer->timeAware()) {
            layer->prepareTimes(*this);
        }
    }
    togglePlay();
}

void MasterMapViewer::togglePlay() {
    if (playing || playWhenReady) {
        playing = false;
        playWhenReady = false;
        playTimer.stop();
        playButton->setText("Loop");
        return;
    }
    if (ticks.size() < 2) {   // the frames are not loaded yet: ask for them and start when they are here
        playWhenReady = true;
        playButton->setText("Loading...");
        status("loading the frames for a loop...");
        for (auto& layer : layers) {
            if (layer->enabled() && layer->timeAware()) {
                layer->prepareTimes(*this);
            }
        }
        return;
    }
    // from the start of the loop, or from where the slider is when it is not at the end
    int first = 0, last = static_cast<int>(ticks.size()) - 1;
    loopBounds(first, last);
    if (timeSlider->value() >= last || timeSlider->value() < first) {
        timeSlider->setValue(first);
    }
    playing = true;
    playButton->setText("Stop");
    playTimer.start();
}

void MasterMapViewer::advance() {
    if (ticks.size() < 2) {
        return;
    }
    int first = 0, last = static_cast<int>(ticks.size()) - 1;
    loopBounds(first, last);
    int next = timeSlider->value() + 1;
    if (next > last || next < first) {
        next = first;   // round again, with a pause at the newest
    }
    goTo(next);
}

namespace {
    // a layer's name for the header of a picture: the last part of its path without the explanation in parentheses ("MRMS (radar-derived products)" -> "MRMS")
    QString headerName(const string& path) {
        auto name = QString::fromStdString(path).section('/', -1);
        for (int open = name.indexOf('('); open >= 0; open = name.indexOf('(')) {
            const int close = name.indexOf(')', open);
            name.remove(open, close < 0 ? name.size() - open : close - open + 1);
        }
        return name.simplified();
    }

    // a credit for the footer without its explanation in parentheses, each once ("NOAA Storm Prediction Center (mesoscale discussions)" -> "NOAA Storm Prediction Center")
    QStringList shortCredits(const QStringList& sources) {
        QStringList out;
        for (const auto& source : sources) {
            auto name = source;
            for (int open = name.indexOf('('); open >= 0; open = name.indexOf('(')) {
                const int close = name.indexOf(')', open);
                name.remove(open, close < 0 ? name.size() - open : close - open + 1);
            }
            for (const auto& part : name.split(QRegularExpression{"[;,]\\s*"}, Qt::SkipEmptyParts)) {
                const auto one = part.simplified();
                if (!one.isEmpty() && !out.contains(one)) {
                    out << one;
                }
            }
        }
        return out;
    }
}

// The whole view as one picture: a header with the view's name, the layers that are on, the time of each frame and the region; the map as it is on the screen
// (legend included) at twice the resolution; a footer with who made the data and when the picture was saved. PNG or PDF.
void MasterMapViewer::paintExport(QPainter& painter, int side, double scale, bool vector) {
    (void)vector;
    const int width = side;
    QStringList names;
    QStringList times;
    QStringList sources;
    for (const auto& layer : layers) {
        if (!layer->enabled()) {
            continue;
        }
        names << headerName(layer->path());
        if (layer->timeAware() && !layer->timeText().empty()) {
            times << QString::fromStdString(layer->timeText());
        }
        const auto source = QString::fromStdString(layer->source());
        if (!source.isEmpty() && !sources.contains(source)) {
            sources << source;
        }
    }
    if (!exportMask.empty()) {
        names << QString::fromStdString("Area: " + exportMaskName + " (the rest lighter)");
    }
    if (exportContext) {   // the lighter ACIS map under the picture: named, with its period, and credited
        names << "ACIS context (lighter)";
        sources << QString::fromStdString(exportContext->source());
    }
    QFont base{painter.font()};
    base.setPixelSize(static_cast<int>(13 * scale));
    QFont bold{base};
    bold.setBold(true);
    bold.setPixelSize(static_cast<int>(17 * scale));
    const int pad = static_cast<int>(8 * scale);
    const int headerHeight = static_cast<int>(66 * scale);
    const int footerHeight = static_cast<int>(38 * scale);   // room for two lines of credits
    painter.fillRect(QRect{0, 0, width, headerHeight}, QColor{250, 250, 250});
    painter.setPen(QColor{25, 25, 25});
    painter.setFont(bold);
    const auto viewName = comboView.getIndex() > 0 ? QString::fromStdString(comboView.getValue()) : QString{"Master map"};
    painter.drawText(QRect{pad, pad / 2, width - 2 * pad, static_cast<int>(24 * scale)}, Qt::AlignVCenter | Qt::AlignLeft, viewName);
    painter.setFont(base);
    painter.setPen(QColor{60, 60, 60});
    const QFontMetrics metrics{base};
    painter.drawText(QRect{pad, static_cast<int>(27 * scale), width - 2 * pad, static_cast<int>(18 * scale)}, Qt::AlignVCenter | Qt::AlignLeft,
        metrics.elidedText(names.isEmpty() ? QString{"No layers on"} : names.join(", "), Qt::ElideRight, width - 2 * pad));   // one line, never over the next
    painter.drawText(QRect{pad, static_cast<int>(45 * scale), width - 2 * pad, static_cast<int>(18 * scale)}, Qt::AlignVCenter | Qt::AlignLeft,
        metrics.elidedText(times.isEmpty() ? QString{"Valid now"} : times.join("   "), Qt::ElideRight, width - 2 * pad));
    // the map, with its legend, as drawn on the screen
    mapView->useLayoutSpace();   // (the layout gives the map its size, after the controls)
    auto * map = mapView->map();
    const double factor = static_cast<double>(width) / std::max(1, map->width());
    painter.save();
    painter.translate(0, headerHeight);
    painter.scale(factor, factor);
    exporting = true;   // (the header says the time: the grey box of the screen would say it twice)
    map->render(&painter, QPoint{}, QRegion{}, QWidget::DrawWindowBackground);   // without the hover popup
    exporting = false;
    painter.restore();
    const int mapBottom = headerHeight + static_cast<int>(map->height() * factor);
    painter.fillRect(QRect{0, mapBottom, width, footerHeight}, QColor{245, 245, 245});
    QFont small{base};
    small.setPixelSize(static_cast<int>(11 * scale));
    painter.setFont(small);
    painter.setPen(QColor{100, 100, 100});
    painter.drawText(QRect{pad, mapBottom, width - 2 * pad, footerHeight}, Qt::AlignVCenter | Qt::AlignLeft | Qt::TextWordWrap,
        (sources.isEmpty() ? QString{} : "Data: " + shortCredits(sources).join(", ") + "  -  ") + "saved " + QDateTime::currentDateTimeUtc().toString("yyyy-MM-dd HH:mm") + " UTC  -  exported by wxqt-grib");
}

// the hours of the model chart as a loop (GIF or video) of the Model Viewer's titled pictures, for the part of the world in view
void MasterMapViewer::saveModelLoop() {
    auto * chart = modelLayer();
    if (chart == nullptr || chart->hourList().empty()) {
        return;
    }
    const auto& hours = chart->hourList();
    QDialog dialog{this};
    dialog.setWindowTitle("Save a loop");
    auto * column = new QVBoxLayout{&dialog};
    column->addWidget(new QLabel{"The forecast hours to put in the loop (each is drawn as the titled picture, for the part of the world in view):", &dialog});
    auto * first = UiStandards::combo(&dialog);
    auto * last = UiStandards::combo(&dialog);
    for (const int h : hours) {
        first->addItem("F" + QString::number(h), h);
        last->addItem("F" + QString::number(h), h);
    }
    const int now = chart->hourNow();
    first->setCurrentIndex(std::max(0, first->findData(now)));
    int end = now;
    for (const int h : hours) {
        if (h >= now && h <= now + 24) {
            end = h;
        }
    }
    last->setCurrentIndex(std::max(0, last->findData(end)));
    auto * row = new QHBoxLayout;
    row->addWidget(new QLabel{"From", &dialog});
    row->addWidget(first);
    row->addWidget(new QLabel{"to", &dialog});
    row->addWidget(last);
    column->addLayout(row);
    auto * buttons = new QDialogButtonBox{QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog};
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    column->addWidget(buttons);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    const int from = first->currentData().toInt(), to = last->currentData().toInt();
    std::vector<int> chosen;
    for (const int h : hours) {
        if (h >= from && h <= to) {
            chosen.push_back(h);
        }
    }
    if (chosen.empty()) {
        return;
    }
    QProgressDialog progress{"Drawing the pictures of the loop...", "Cancel", 0, static_cast<int>(chosen.size()), this};
    progress.setWindowModality(Qt::WindowModal);
    progress.setMinimumDuration(0);
    std::vector<QByteArray> frames;
    string problem;
    for (size_t i = 0; i < chosen.size(); i++) {
        progress.setValue(static_cast<int>(i));
        progress.setLabelText(QString{"Drawing F%1 (%2 of %3)..."}.arg(chosen[i]).arg(i + 1).arg(chosen.size()));
        QCoreApplication::processEvents();
        if (progress.wasCanceled()) {
            return;
        }
        QImage image;
        if (!chart->titled(*this, image, problem, chosen[i])) {
            QMessageBox::warning(this, "Save a loop", QString::fromStdString("F" + std::to_string(chosen[i]) + ": " + problem));
            return;
        }
        QByteArray bytes;
        QBuffer buffer{&bytes};
        buffer.open(QIODevice::WriteOnly);
        image.save(&buffer, "PNG");
        frames.push_back(bytes);
    }
    progress.setValue(static_cast<int>(chosen.size()));
    const int interval = speedCombo->currentIndex() == 0 ? 1200 : speedCombo->currentIndex() == 1 ? 650 : 280;
    const auto name = QString::fromStdString(chart->modelName() + "_loop_F" + std::to_string(from) + "-F" + std::to_string(to));
    UtilityAnimationExport::saveWithDialog(this, frames.size() >= 2 ? frames : std::vector<QByteArray>{}, interval, frames.front(), name, QByteArray{}, false, name);
}

// The frames of a history of initial states: for each time the layer is put at it (the run at that time, its first hour) and the whole world exported as it is, quietly, to a picture that is read
// back. `progress(i)` is asked before each one and says false to stop. The times that gave no picture are named in `skipped`. False when stopped.
// A strip under a picture of the history: the vortex's numbers through the season (the zonal-mean wind on the circle of 60 degrees, and the cap's mean temperature when the chart has it), one value
// per picture, the line to the picture drawn bold with a ring at it. `level` names the chart's level ("10 mb"), `south` the southern winter.
static QByteArray withStrip(const QByteArray& png, size_t at, const std::vector<QDateTime>& when, const std::vector<double>& wind, const std::vector<double>& temperature, const QString& level, bool south, bool fahrenheit) {
    QImage picture;
    if (!picture.loadFromData(png, "PNG")) {
        return png;
    }
    const bool hasTemperature = std::any_of(temperature.begin(), temperature.end(), [] (double t) { return !std::isnan(t); });
    const int w = picture.width();
    const int band = std::max(150, w * 22 / 100);
    QImage out{w, picture.height() + band, QImage::Format_ARGB32};
    out.fill(Qt::white);
    QPainter painter{&out};
    painter.setRenderHint(QPainter::Antialiasing);
    painter.drawImage(0, 0, picture);
    const double unit = w / 1200.0;   // (sizes as for a picture 1200 pixels wide)
    QFont font = painter.font();
    font.setPixelSize(std::max(10, static_cast<int>(std::lround(13 * unit))));
    painter.setFont(font);
    const QRectF plot{70 * unit, picture.height() + 34 * unit, w - 140 * unit, band - 34 * unit - 28 * unit};
    const auto range = [] (const std::vector<double>& v, bool includeZero) {
        double low = includeZero ? 0.0 : 1e9, high = includeZero ? 0.0 : -1e9;
        for (const double x : v) {
            if (!std::isnan(x)) {
                low = std::min(low, x);
                high = std::max(high, x);
            }
        }
        const double pad = std::max(1.0, (high - low) * 0.08);
        return std::pair{low - pad, high + pad};
    };
    const auto [windLow, windHigh] = range(wind, true);
    const auto [tempLow, tempHigh] = range(temperature, false);
    const size_t n = when.size();
    const auto x = [&] (size_t i) { return plot.left() + (n > 1 ? plot.width() * static_cast<double>(i) / static_cast<double>(n - 1) : 0.0); };
    const auto yWind = [&] (double v) { return plot.bottom() - plot.height() * (v - windLow) / (windHigh - windLow); };
    const auto yTemp = [&] (double v) { return plot.bottom() - plot.height() * (v - tempLow) / (tempHigh - tempLow); };
    painter.setPen(QPen{QColor{190, 190, 190}, std::max(1.0, unit)});
    painter.drawRect(plot);
    painter.setPen(QPen{QColor{110, 110, 110}, std::max(1.0, unit), Qt::DashLine});   // the zero line: the winds reverse where the wind crosses it
    painter.drawLine(QPointF{plot.left(), yWind(0.0)}, QPointF{plot.right(), yWind(0.0)});
    const auto line = [&] (const std::vector<double>& v, const std::function<double(double)>& y, const QColor& color, size_t upTo) {
        for (const bool bold : {false, true}) {
            QPainterPath path;
            bool started = false;
            for (size_t i = 0; i < v.size(); i++) {
                if (std::isnan(v[i]) || (bold && i > upTo)) {
                    started = false;
                    continue;
                }
                const QPointF p{x(i), y(v[i])};
                if (!started) {
                    path.moveTo(p);
                    started = true;
                } else {
                    path.lineTo(p);
                }
            }
            QColor c = color;
            c.setAlpha(bold ? 255 : 70);
            painter.setPen(QPen{c, (bold ? 2.4 : 1.2) * unit});
            painter.setBrush(Qt::NoBrush);
            painter.drawPath(path);
        }
        if (at < v.size() && !std::isnan(v[at])) {
            painter.setPen(QPen{Qt::white, 1.5 * unit});
            painter.setBrush(color);
            painter.drawEllipse(QPointF{x(at), y(v[at])}, 4.5 * unit, 4.5 * unit);
        }
    };
    const QColor windColor{30, 90, 190}, tempColor{200, 70, 40};
    line(wind, yWind, windColor, at);
    if (hasTemperature) {
        line(temperature, yTemp, tempColor, at);
    }
    // the scales: the wind at the left, the temperature at the right; the dates under
    painter.setPen(windColor);
    painter.drawText(QRectF{2 * unit, plot.top() - 8 * unit, plot.left() - 8 * unit, 16 * unit}, Qt::AlignRight | Qt::AlignVCenter, QString::number(windHigh, 'f', 0));
    painter.drawText(QRectF{2 * unit, plot.bottom() - 8 * unit, plot.left() - 8 * unit, 16 * unit}, Qt::AlignRight | Qt::AlignVCenter, QString::number(windLow, 'f', 0));
    painter.drawText(QRectF{2 * unit, yWind(0.0) - 8 * unit, plot.left() - 8 * unit, 16 * unit}, Qt::AlignRight | Qt::AlignVCenter, "0");
    if (hasTemperature) {
        painter.setPen(tempColor);
        painter.drawText(QRectF{plot.right() + 6 * unit, plot.top() - 8 * unit, 64 * unit, 16 * unit}, Qt::AlignLeft | Qt::AlignVCenter, QString::number(tempHigh, 'f', 0));
        painter.drawText(QRectF{plot.right() + 6 * unit, plot.bottom() - 8 * unit, 64 * unit, 16 * unit}, Qt::AlignLeft | Qt::AlignVCenter, QString::number(tempLow, 'f', 0));
    }
    painter.setPen(QColor{60, 60, 60});
    painter.drawText(QRectF{plot.left(), plot.bottom() + 4 * unit, 200 * unit, 18 * unit}, Qt::AlignLeft | Qt::AlignTop, when.front().toString("MMM d"));
    painter.drawText(QRectF{plot.right() - 200 * unit, plot.bottom() + 4 * unit, 200 * unit, 18 * unit}, Qt::AlignRight | Qt::AlignTop, when.back().toString("MMM d"));
    painter.drawText(QRectF{plot.center().x() - 100 * unit, plot.bottom() + 4 * unit, 200 * unit, 18 * unit}, Qt::AlignHCenter | Qt::AlignTop, when[at].toString("yyyy-MM-dd HH") + "Z");
    // the words: what is plotted and the value at this picture
    QString words = QString{"%1 zonal-mean wind at %2 (m/s)"}.arg(level.isEmpty() ? "The" : level).arg(south ? "60\u00b0S" : "60\u00b0N");
    if (!std::isnan(wind[at])) {
        words += QString{": %1"}.arg(wind[at], 0, 'f', 1);
    }
    painter.setPen(windColor);
    painter.drawText(QRectF{plot.left(), picture.height() + 6 * unit, plot.width() * 0.55, 22 * unit}, Qt::AlignLeft | Qt::AlignVCenter, words);
    if (hasTemperature) {
        QString tempWords = QString{"Mean temperature beyond 60\u00b0%1 (\u00b0%2)"}.arg(south ? "S" : "N", fahrenheit ? "F" : "C");
        if (!std::isnan(temperature[at])) {
            tempWords += QString{": %1"}.arg(temperature[at], 0, 'f', 1);
        }
        painter.setPen(tempColor);
        painter.drawText(QRectF{plot.left() + plot.width() * 0.5, picture.height() + 6 * unit, plot.width() * 0.5, 22 * unit}, Qt::AlignRight | Qt::AlignVCenter, tempWords);
    }
    painter.end();
    QByteArray bytes;
    QBuffer buffer{&bytes};
    buffer.open(QIODevice::WriteOnly);
    out.save(&buffer, "PNG");
    return bytes;
}

// The frames of a history of initial states: for each time the layer is put at it (the run at that time, its first hour) and the whole world exported as it is, quietly, to a picture that is read
// back. `progress(i)` is asked before each one and says false to stop. The times that gave no picture are named in `skipped`. False when stopped. `strip`: each picture has the vortex's numbers
// through the whole history drawn under it (when the chart gives none, there is no strip).
bool MasterMapViewer::initialStateFrames(const std::vector<QDateTime>& when, GlobeMapView::Projection projection, int width, std::vector<QByteArray>& frames, std::vector<QString>& skipped, const std::function<bool(size_t)>& progress, bool strip, const QDateTime& changeFrom) {
    auto * chart = modelLayer();
    if (chart == nullptr) {
        return false;
    }
    QTemporaryDir folder;
    changeSince = changeFrom;
    changeBase.clear();
    changeBaseWhen = QDateTime{};
    struct Reset {   // (however the history ends, the next export is the chart itself)
        MasterMapViewer * self;
        ~Reset() { self->changeSince = QDateTime{}; self->changeBase.clear(); }
    } reset{this};
    std::vector<QDateTime> made;   // the times that gave a picture, and their numbers
    std::vector<double> wind, temperature;
    for (size_t i = 0; i < when.size(); i++) {
        if (!progress(i)) {
            return false;
        }
        chart->setAsOf(when[i], *this);   // the run at that time, its first hour
        const QString file = folder.filePath(QString{"frame%1.png"}.arg(i, 5, 10, QChar{'0'}));
        vortexNumbers = {};
        exportWorldTo(file, projection, 0.0, width, true, true, true);
        QFile written{file};
        if (written.open(QIODevice::ReadOnly)) {
            frames.push_back(written.readAll());
            written.close();
            QFile::remove(file);
            made.push_back(when[i]);
            wind.push_back(vortexNumbers.wind);
            temperature.push_back(vortexNumbers.capTemperature);
        } else {
            skipped.push_back(when[i].toString("MM-dd HH") + "Z");
        }
    }
    if (strip && !frames.empty() && std::any_of(wind.begin(), wind.end(), [] (double v) { return !std::isnan(v); })) {
        // the level of the chart ("10_wnd_ht": 10 mb)
        const auto id = QString::fromStdString(chart->chartId());
        const QString level = id.section('_', 0, 0).toInt() > 0 ? id.section('_', 0, 0) + " mb" : QString{};
        const bool fahrenheit = UIPreferences::unitsF;   // (the legend follows the user's units: so does the strip)
        if (fahrenheit) {
            for (auto& t : temperature) {
                t = t * 1.8 + 32.0;
            }
        }
        for (size_t i = 0; i < frames.size(); i++) {
            frames[i] = withStrip(frames[i], i, made, wind, temperature, level, projection == GlobeMapView::Projection::PolarSouth, fahrenheit);
        }
    }
    return true;
}

// The model chart's initial state (the f000 of the run at each time) from one date to another, each drawn on a world projection (the north polar one is the polar vortex), as a loop. The layer is
// put at each time in turn (the run at that time, hour 0) and the whole world is exported as it is for one picture.
void MasterMapViewer::saveInitialStates() {
    auto * chart = modelLayer();
    if (chart == nullptr) {
        return;
    }
    QDialog dialog{this};
    dialog.setWindowTitle("Save a history of initial states");
    auto * column = new QVBoxLayout{&dialog};
    column->addWidget(new QLabel{"The chart's initial state (the first hour of each run: what the model started from) at each time between the two dates, one picture each on a world map projection, as a loop. "
                                 "A picture needs the whole world's fields of that run (a few megabytes): a season of four a day takes a while.", &dialog});
    static_cast<QLabel *>(column->itemAt(0)->widget())->setWordWrap(true);
    const auto now = QDateTime::currentDateTimeUtc();
    // the default start: the first of October of this season (the vortex forms in the autumn), or of the year before when it is not yet October
    const int seasonYear = now.date().month() >= 10 ? now.date().year() : now.date().year() - 1;
    auto * from = new QDateTimeEdit{QDateTime{QDate{seasonYear, 10, 1}, QTime{0, 0}, QTimeZone::utc()}, &dialog};
    auto * to = new QDateTimeEdit{QDateTime{now.date(), QTime{now.time().hour() / 6 * 6, 0}, QTimeZone::utc()}.addSecs(-6 * 3600), &dialog};
    for (auto * edit : {from, to}) {
        edit->setDisplayFormat("yyyy-MM-dd HH:mm 'Z'");
        edit->setTimeZone(QTimeZone::utc());
    }
    auto * step = UiStandards::combo(&dialog);
    for (const int hours : {6, 12, 24}) {
        step->addItem(QString{"Every %1 hours"}.arg(hours), hours);
    }
    step->setCurrentIndex(2);
    auto * projection = UiStandards::combo(&dialog);
    projection->addItem("North polar (the pole to 30 N)", static_cast<int>(GlobeMapView::Projection::PolarNorth));
    projection->addItem("South polar (the pole to 30 S)", static_cast<int>(GlobeMapView::Projection::PolarSouth));
    projection->addItem("Equal Earth", static_cast<int>(GlobeMapView::Projection::EqualEarth));
    auto * width = UiStandards::combo(&dialog);
    for (const int w : {800, 1200, 1600}) {
        width->addItem(QString::number(w) + " pixels wide", w);
    }
    width->setCurrentIndex(1);
    auto * form = new QFormLayout;
    form->addRow("From", from);
    form->addRow("To", to);
    form->addRow("Step", step);
    form->addRow("Map", projection);
    form->addRow("Size", width);
    column->addLayout(form);
    auto * barbs = barbDensityCombo(&dialog);
    form->addRow("Wind barbs", barbs);
    auto * changeBox = new QCheckBox{"Show the change since the initial state of", &dialog};
    auto * since = new QDateTimeEdit{from->dateTime(), &dialog};
    since->setDisplayFormat("yyyy-MM-dd HH:mm 'Z'");
    since->setTimeZone(QTimeZone::utc());
    since->setEnabled(false);
    QObject::connect(changeBox, &QCheckBox::toggled, since, &QWidget::setEnabled);
    {
        auto * changeRow = new QHBoxLayout;
        changeRow->addWidget(changeBox);
        changeRow->addWidget(since, 1);
        column->addLayout(changeRow);
    }
    auto * stripBox = new QCheckBox{"Add the vortex strip under each picture: the zonal-mean wind at 60\u00b0 (and the polar cap's temperature on a temperature chart) through the dates", &dialog};
    stripBox->setToolTip("One value per picture, the line drawn up to the picture shown. The wind's change of sign (to below zero) is a sudden warming. Needs a chart with the wind (barbs): the strip is left out when it has none");
    column->addWidget(stripBox);
    auto * count = new QLabel{&dialog};
    const auto showCount = [from, to, step, count] {
        const long seconds = from->dateTime().secsTo(to->dateTime());
        const int n = seconds < 0 ? 0 : static_cast<int>(seconds / (3600L * step->currentData().toInt())) + 1;
        count->setText(QString::number(n) + " pictures");
    };
    QObject::connect(from, &QDateTimeEdit::dateTimeChanged, &dialog, showCount);
    QObject::connect(to, &QDateTimeEdit::dateTimeChanged, &dialog, showCount);
    QObject::connect(step, &QComboBox::currentIndexChanged, &dialog, showCount);
    showCount();
    column->addWidget(count);
    auto * buttons = new QDialogButtonBox{QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog};
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    column->addWidget(buttons);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    if (barbs->currentData().toInt() != Utility::readPrefInt("BARB_SPACING", 100)) {   // (the setting is the master map's own: its box follows)
        Utility::writePrefInt("BARB_SPACING", barbs->currentData().toInt());
        if (barbDensityBox != nullptr) {
            const int at = barbDensityBox->findData(barbs->currentData().toInt());
            QSignalBlocker blocker{barbDensityBox};
            if (at >= 0) {
                barbDensityBox->setCurrentIndex(at);
            }
        }
    }
    std::vector<QDateTime> when;
    for (auto t = from->dateTime().toUTC(); t <= to->dateTime().toUTC(); t = t.addSecs(3600LL * step->currentData().toInt())) {
        when.push_back(t);
    }
    if (when.empty()) {
        return;
    }
    const auto chosenProjection = static_cast<GlobeMapView::Projection>(projection->currentData().toInt());
    if (GlobeMapView::isPolar(chosenProjection)) {
        GlobeMapView::setPolarFrame(30, false);
    }
    QProgressDialog progress{"Drawing the initial states...", "Cancel", 0, static_cast<int>(when.size()), this};
    progress.setWindowModality(Qt::WindowModal);
    progress.setMinimumDuration(0);
    std::vector<QByteArray> frames;
    std::vector<QString> skipped;
    const bool finished = initialStateFrames(when, chosenProjection, width->currentData().toInt(), frames, skipped, [&progress, &when] (size_t i) {
        progress.setValue(static_cast<int>(i));
        progress.setLabelText(QString{"Drawing %1 (%2 of %3)..."}.arg(when[i].toString("yyyy-MM-dd HH") + "Z").arg(i + 1).arg(when.size()));
        QCoreApplication::processEvents();
        return !progress.wasCanceled();
    }, stripBox->isChecked(), changeBox->isChecked() ? since->dateTime().toUTC() : QDateTime{});
    if (!finished) {
        return;
    }
    progress.setValue(static_cast<int>(when.size()));
    if (frames.empty()) {
        QMessageBox::warning(this, "Save a history", "No picture could be drawn: the chart may not be in the runs of those times.");
        return;
    }
    if (!skipped.empty()) {
        QMessageBox::information(this, "Save a history", QString{"%1 of the times had no picture (%2) and are left out."}.arg(skipped.size()).arg(QStringList{skipped.begin(), skipped.begin() + std::min<size_t>(skipped.size(), 6)}.join(", ")));
    }
    const int interval = speedCombo->currentIndex() == 0 ? 1200 : speedCombo->currentIndex() == 1 ? 650 : 280;
    const auto name = QString::fromStdString(chart->modelName() + "_" + chart->chartId() + "_initial_" + when.front().toString("yyyyMMddHH").toStdString() + "-" + when.back().toString("yyyyMMddHH").toStdString());
    UtilityAnimationExport::saveWithDialog(this, frames.size() >= 2 ? frames : std::vector<QByteArray>{}, interval, frames.front(), name, QByteArray{}, false, name);
}

// The polar vortex through the season as one picture: the zonal-mean wind on the circle of 60 degrees, a row for each level the model has wind charts for, a column for each time.
void MasterMapViewer::saveVortexSection() {
    auto * chart = modelLayer();
    if (chart == nullptr) {
        return;
    }
    QDialog dialog{this};
    dialog.setWindowTitle("Save the vortex section");
    auto * column = new QVBoxLayout{&dialog};
    auto * about = new QLabel{"The zonal-mean wind on the circle of 60 degrees from the model's initial states (the first hour of each run), a row for each level that has a wind chart and a column for each time. "
                              "Blue is wind from the east: a sudden warming shows as the blue going down from the top. It reads every level of every run (a season of two a day takes several minutes).", &dialog};
    about->setWordWrap(true);
    column->addWidget(about);
    const auto now = QDateTime::currentDateTimeUtc();
    const int seasonYear = now.date().month() >= 10 ? now.date().year() : now.date().year() - 1;
    auto * from = new QDateTimeEdit{QDateTime{QDate{seasonYear, 10, 1}, QTime{0, 0}, QTimeZone::utc()}, &dialog};
    auto * to = new QDateTimeEdit{QDateTime{now.date(), QTime{now.time().hour() / 6 * 6, 0}, QTimeZone::utc()}.addSecs(-6 * 3600), &dialog};
    for (auto * edit : {from, to}) {
        edit->setDisplayFormat("yyyy-MM-dd HH:mm 'Z'");
        edit->setTimeZone(QTimeZone::utc());
    }
    auto * step = UiStandards::combo(&dialog);
    for (const int hours : {6, 12, 24}) {
        step->addItem(QString{"Every %1 hours"}.arg(hours), hours);
    }
    step->setCurrentIndex(1);
    auto * hemisphere = UiStandards::combo(&dialog);
    hemisphere->addItem("North (60 N)", false);
    hemisphere->addItem("South (60 S)", true);
    auto * form = new QFormLayout;
    form->addRow("From", from);
    form->addRow("To", to);
    form->addRow("Step", step);
    form->addRow("Hemisphere", hemisphere);
    auto * scalePerRow = new QCheckBox{"Scale each level's row by its own largest wind", &dialog};
    scalePerRow->setToolTip("On: the 1 mb winds (60 m/s) do not wash out the 500 mb ones (15): each row has its own scale, written at its right. Off: one scale for every row.");
    scalePerRow->setChecked(true);
    auto * picture = UiStandards::combo(&dialog);
    picture->addItem("The wind by level and time (a row for each level)", 0);
    picture->addItem("The waves of one level: wave 1 and 2 of the height, with the wind (a graph)", 1);
    picture->addItem("The wind by latitude and time, at one level (a row for each 5 degrees)", 2);
    auto * waveLevel = UiStandards::combo(&dialog);
    for (const int mb : {1, 2, 5, 10, 20, 30, 50, 70, 100}) {
        waveLevel->addItem(QString::number(mb) + " mb", mb);
    }
    waveLevel->setCurrentIndex(3);
    waveLevel->setEnabled(false);
    QObject::connect(picture, &QComboBox::currentIndexChanged, waveLevel, [picture, waveLevel] { waveLevel->setEnabled(picture->currentData().toInt() >= 1); });
    form->insertRow(0, "Picture", picture);
    form->addRow("Level (waves, latitudes)", waveLevel);
    column->addLayout(form);
    column->addWidget(scalePerRow);
    auto * buttons = new QDialogButtonBox{QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog};
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    column->addWidget(buttons);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    std::vector<QDateTime> when;
    for (auto t = from->dateTime().toUTC(); t <= to->dateTime().toUTC(); t = t.addSecs(3600LL * step->currentData().toInt())) {
        when.push_back(t);
    }
    if (when.size() < 2) {
        QMessageBox::warning(this, "Save the vortex section", "Two times at least are needed: the end is before the start.");
        return;
    }
    const std::string model = chart->modelName();
    const bool south = hemisphere->currentData().toBool();
    const std::vector<int> levels{1, 2, 5, 10, 20, 30, 50, 70, 100, 200, 300, 500, 850};   // (the levels with no wind chart are left out)
    QProgressDialog progress{"Reading the winds...", "Cancel", 0, static_cast<int>(when.size()), this};
    progress.setWindowModality(Qt::WindowModal);
    progress.setMinimumDuration(0);
    std::atomic<size_t> reached{0};
    std::atomic<bool> stop{false};
    VortexSection::Series series;
    VortexSection::Waves waves;
    const bool rowScale = scalePerRow->isChecked();
    const bool wavesWanted = picture->currentData().toInt() == 1, latitudesWanted = picture->currentData().toInt() == 2;
    const int wavesAt = waveLevel->currentData().toInt();
    bool ok = false;
    QEventLoop loop;
    QTimer ticker;
    QObject::connect(&ticker, &QTimer::timeout, &progress, [&] {
        progress.setValue(static_cast<int>(reached.load()));
        progress.setLabelText(QString{"Reading %1 (%2 of %3)..."}.arg(when[std::min(reached.load(), when.size() - 1)].toString("yyyy-MM-dd HH") + "Z").arg(reached.load() + 1).arg(when.size()));
        if (progress.wasCanceled()) {
            stop = true;
        }
    });
    ticker.start(250);
    new FutureVoid{this, [&] {
        const auto step = [&] (size_t i, size_t) { reached = i; return !stop.load(); };
        ok = wavesWanted ? VortexSection::collectWaves(model, when, wavesAt, south, waves, step) : latitudesWanted ? VortexSection::collectLatitudes(model, when, wavesAt, south, series, step) : VortexSection::collect(model, when, levels, south, series, step);
    }, [&loop] { loop.quit(); }};
    loop.exec();
    ticker.stop();
    progress.close();
    if (stop.load()) {
        return;
    }
    const auto title = QString::fromStdString(model) + " initial states, " + when.front().toString("yyyy-MM-dd") + " to " + when.back().toString("yyyy-MM-dd");
    if (series.perRow && !rowScale) {
        series.perRow = false;
    }
    const auto image = !ok ? QImage{} : wavesWanted ? VortexSection::drawWaves(waves, 1400, title) : VortexSection::draw(series, 1400, title);
    if (image.isNull()) {
        QMessageBox::warning(this, "Save the vortex section", "No wind could be read: the model has no wind charts in the runs of those times.");
        return;
    }
    const auto path = QFileDialog::getSaveFileName(this, "Save the vortex section", ChartExport::startFolder() + "/" + ChartExport::fileName(wavesWanted ? "vortex waves" : latitudesWanted ? "vortex latitudes" : "vortex section", "png"), "PNG image (*.png)");
    if (!path.isEmpty() && !image.save(path, "PNG")) {
        QMessageBox::warning(this, "Save the vortex section", "The file could not be written: " + path);
    }
}

bool MasterMapViewer::saveModelChart(const QString& path, string& problem) {
    for (const auto& layer : layers) {
        if (layer->id() == "model/chart" && layer->enabled()) {
            QImage image;
            GfsChart::Probe probe;
            if (!static_cast<ModelChartLayer *>(layer.get())->titled(*this, image, problem, -1, &probe)) {
                return false;
            }
            const bool veilIt = !exportMask.empty() || (qEnvironmentVariable("WXQT_VEIL") == "yes" && !officeOutline.empty());   // (the variable is for testing the outline chosen on the map)
            if (veilIt && probe.valid()) {   // the area chosen at full color, the rest of the chart lighter, its outline drawn
                const auto & rings = !exportMask.empty() ? exportMask : officeOutline;
                {
                    QPainterPath inside;
                    for (const auto& ring : rings) {
                        QPolygonF shape;
                        for (const auto& point : ring) {
                            double fx = 0, fy = 0;
                            if (probe.placeAnywhere(point.x(), point.y(), fx, fy)) {
                                shape << QPointF{fx * image.width(), fy * image.height()};
                            }
                        }
                        inside.addPolygon(shape);
                        inside.closeSubpath();
                    }
                    const QRectF mapRect{probe.areaLeft / probe.imageWidth * image.width(), probe.areaTop / probe.imageHeight * image.height(), probe.areaWidth / probe.imageWidth * image.width(),
                                         probe.areaHeight / probe.imageHeight * image.height()};
                    QPainterPath veil;
                    veil.addRect(mapRect);
                    QPainter painter{&image};
                    painter.setRenderHint(QPainter::Antialiasing, true);
                    painter.setClipRect(mapRect);
                    painter.setPen(Qt::NoPen);
                    painter.setBrush(QColor{250, 250, 252, 150});
                    painter.drawPath(veil.subtracted(inside));
                    painter.setBrush(Qt::NoBrush);
                    painter.setPen(QPen{QColor{20, 20, 30}, std::max(2.0, image.width() / 600.0)});
                    painter.drawPath(inside);
                }
            }
            if (!image.save(path, "PNG")) {
                problem = "the file could not be written: " + path.toStdString();
                return false;
            }
            return true;
        }
    }
    problem = "no model chart is on the map";
    return false;
}

// the whole world on an equal-area projection as one picture (the layers painted into a skin of the world, then projected), with the header, the legend and the credits
void MasterMapViewer::exportWorld(bool fullResolution) {
    QDialog dialog{this};
    dialog.setWindowTitle("Export the whole world");
    auto * column = new QVBoxLayout{&dialog};
    column->addWidget(new QLabel{"The layers as they are on the map, over the whole world, with nothing stretched toward the poles as on Mercator: Robinson is the compromise the United Nations' world maps use; Equal Earth and Mollweide keep areas true.", &dialog});
    auto * projectionBox = UiStandards::combo(&dialog);
    // the first choice: the projection that suits the part of the world in view (a polar one for a view of the pole, else Equal Earth centred on the view)
    projectionBox->addItem("Automatic: the best for what is in view", -1);
    projectionBox->addItem("Robinson (the United Nations' world maps)", static_cast<int>(GlobeMapView::Projection::Robinson));
    projectionBox->addItem("Equal Earth (equal area)", static_cast<int>(GlobeMapView::Projection::EqualEarth));
    projectionBox->addItem("Mollweide (equal area)", static_cast<int>(GlobeMapView::Projection::Mollweide));
    projectionBox->addItem("North polar (the pole to 20 N: the polar vortex)", static_cast<int>(GlobeMapView::Projection::PolarNorth));
    projectionBox->addItem("South polar (the pole to 20 S)", static_cast<int>(GlobeMapView::Projection::PolarSouth));
    auto * centerBox = UiStandards::combo(&dialog);
    centerBox->addItem("Centered on Greenwich (0)", 0);
    centerBox->addItem("Centered on the Americas (-100)", -100);
    centerBox->addItem("Centered on the Pacific (180)", 180);
    centerBox->addItem("Centered on Asia (90)", 90);
    auto * widthBox = UiStandards::combo(&dialog);
    const auto standardWidths = [widthBox] {
        widthBox->clear();
        for (const int w : {2400, 3600, 4800, 6000}) {
            widthBox->addItem(QString::number(w) + " pixels wide", w);
        }
        widthBox->setCurrentIndex(1);
    };
    standardWidths();
    // the polar maps: how far from the pole the sides reach, and a circle (the hemisphere) or a wide frame (as a polar vortex chart)
    auto * reachBox = UiStandards::combo(&dialog);
    for (const int lat : {0, 10, 20, 30, 40, 50}) {
        reachBox->addItem(lat == 0 ? QString{"Reaches to the equator (the whole hemisphere)"} : QString{"Reaches to %1 degrees latitude"}.arg(lat), lat);
    }
    reachBox->setCurrentIndex(3);
    auto * frameBox = UiStandards::combo(&dialog);
    frameBox->addItem("Wide frame, filled to the corners (a polar vortex chart)", 1);
    frameBox->addItem("Circle (the whole hemisphere to that latitude)", 0);
    auto * graticuleBox = new QCheckBox{"Lines of latitude and longitude, with their numbers", &dialog};
    graticuleBox->setChecked(true);
    const auto polarControls = [=] {
        const bool polar = projectionBox->currentData().toInt() >= 0 && GlobeMapView::isPolar(static_cast<GlobeMapView::Projection>(projectionBox->currentData().toInt()));
        reachBox->setVisible(polar);
        frameBox->setVisible(polar);
    };
    QObject::connect(projectionBox, &QComboBox::currentIndexChanged, [=] (int) { polarControls(); });
    column->addWidget(projectionBox);
    column->addWidget(reachBox);
    column->addWidget(frameBox);
    column->addWidget(centerBox);
    column->addWidget(widthBox);
    column->addWidget(graticuleBox);
    polarControls();
    // high resolution: the model chart (or the combo) painted from the model grids themselves, as big as the finest model has detail
    string specChart;
    vector<string> specModels;
    QDateTime specWhen;
    QCheckBox * highBox = nullptr;
    int nativeWidth = 0;
    if (modelSpec(specChart, specModels, specWhen)) {
        double finest = 1e9;
        for (const auto& name : specModels) {
            if (const double km = ComboChartLayer::kmOf(name); km > 0.0) {
                finest = std::min(finest, km);
            }
        }
        // one pixel for a grid cell along the equator: the width beyond which zooming in shows nothing new
        nativeWidth = finest < 1e8 ? std::clamp(static_cast<int>(std::lround(360.0 * 111.32 / finest / 500.0)) * 500, 4000, 16000) : 10000;
        highBox = new QCheckBox{QString{"High resolution: the model data at its own resolution (finest here %1 km), the model chart only, no other layers"}.arg(finest < 1e8 ? QString::number(finest, 'f', 1) : QString{"?"}), &dialog};
        column->addWidget(highBox);
        QObject::connect(highBox, &QCheckBox::toggled, [=] (bool on) {
            if (!on) {
                standardWidths();
                return;
            }
            widthBox->clear();
            widthBox->addItem(QString{"Native: %1 pixels wide (as much detail as the models have)"}.arg(nativeWidth), nativeWidth);
            for (const int w : {8000, 10000, 12000, 16000}) {
                if (w != nativeWidth) {
                    widthBox->addItem(QString::number(w) + " pixels wide", w);
                }
            }
            widthBox->setCurrentIndex(0);
        });
        if (fullResolution) {
            highBox->setChecked(true);
        }
    }
    auto * buttons = new QDialogButtonBox{QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog};
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    column->addWidget(buttons);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    auto projection = static_cast<GlobeMapView::Projection>(std::max(0, projectionBox->currentData().toInt()));
    double centre = centerBox->currentData().toDouble();
    const int width = widthBox->currentData().toInt();
    int autoReach = 0;
    bool autoPolar = false;
    if (projectionBox->currentData().toInt() < 0) {   // automatic: from the view
        const auto topLeft = mapView->toLatLon(QPointF{0.0, 0.0});
        const auto bottomRight = mapView->toLatLon(QPointF{static_cast<double>(mapView->pixelWidth()), static_cast<double>(mapView->pixelHeight())});
        const double north = std::min(topLeft.first, 90.0), south = std::max(bottomRight.first, -90.0);
        double lonSpan = bottomRight.second - topLeft.second;
        const auto middle = mapView->toLatLon(QPointF{mapView->pixelWidth() / 2.0, mapView->pixelHeight() / 2.0});
        const double latMiddle = middle.first;
        const bool wholeWorld = north - south > 100.0 || lonSpan > 300.0;   // the whole world (or most of its latitudes) is in view
        centre = lonSpan > 300.0 ? 0.0 : std::round(middle.second / 10.0) * 10.0;
        if (!wholeWorld && (latMiddle >= 55.0 || latMiddle <= -55.0 || north >= 80.0 || south <= -80.0)) {   // the pole is in the view, or it is a high latitude view: from the pole, as far as the view reaches
            const bool northern = (north >= 80.0 && south > -80.0) || latMiddle > 0.0;
            projection = northern ? GlobeMapView::Projection::PolarNorth : GlobeMapView::Projection::PolarSouth;
            const double edge = northern ? south : -north;   // the latitude the far side of the view reaches (toward the equator)
            autoPolar = true;
            autoReach = 0;
            for (const int lat : {0, 10, 20, 30, 40, 50}) {
                if (lat <= edge + 1.0e-6) {
                    autoReach = lat;
                }
            }
        } else {
            projection = GlobeMapView::Projection::EqualEarth;   // areas true: the pictures of the weather and the night lights compare fairly, and nothing is stretched toward the poles
        }
    }
    const auto path = QFileDialog::getSaveFileName(this, "Export the whole world", ChartExport::startFolder() + "/" + ChartExport::fileName("world map", "png"), "PNG image (*.png)");
    if (path.isEmpty()) {
        return;
    }
    if (GlobeMapView::isPolar(projection)) {
        if (autoPolar) {
            GlobeMapView::setPolarFrame(autoReach, false);
        } else {
            GlobeMapView::setPolarFrame(reachBox->currentData().toDouble(), frameBox->currentData().toInt() == 1);
        }
    }
    exportWorldTo(path, projection, centre, width, highBox != nullptr && highBox->isChecked(), graticuleBox->isChecked());
}

// what the model chart (or the combo) on the map is: the chart, the models of the stack, the valid time
bool MasterMapViewer::modelSpec(string& chart, vector<string>& models, QDateTime& when) const {
    chart.clear();
    models.clear();
    for (const auto& layer : layers) {
        if (layer->enabled() && layer->id() == "model/combo") {
            const auto * combo = static_cast<ComboChartLayer *>(layer.get());
            chart = combo->chart();
            models = combo->modelNames();
            when = combo->validTime();
        }
    }
    if (chart.empty()) {
        if (const auto * one = modelLayer()) {
            chart = one->chartId();
            models = {one->modelName()};
            when = one->validTime();
        }
    }
    if (chart.empty()) {
        return false;
    }
    if (!when.isValid()) {
        when = timePick->dateTime().toUTC();
    }
    bool global = false;   // a regional model alone gets a global one under it
    for (const auto& m : models) {
        global = global || ComboChartLayer::kmOf(m) >= 20.0;
    }
    if (!global) {
        for (const char * base : {"IFS", "GFS"}) {
            if (GfsChart::product(chart, base) != nullptr) {
                models.push_back(base);
                break;
            }
        }
    }
    return true;
}

void MasterMapViewer::exportWorldTo(const QString& path, GlobeMapView::Projection projection, double centre, int width, bool highResolution, bool graticule, bool quiet) {
    status("drawing the world ...");
    QCoreApplication::processEvents();
    vector<MapLegendRow> changeRows;
    vector<MapLegendRow> crossRows;   // the other model's field laid over the chart, when there is one
    QImage world;
    string highNote;
    {   // a polar map with a model chart on the map is always painted from the model's grid (the Mercator picture stops at 85 degrees, short of the pole)
        string chart;
        vector<string> models;
        QDateTime when;
        if (GlobeMapView::isPolar(projection) && !highResolution && modelSpec(chart, models, when)) {
            highResolution = true;
        }
    }
    if (highResolution) {
        string chart;
        vector<string> models;
        QDateTime when;
        if (!modelSpec(chart, models, when)) {
            QMessageBox::warning(this, "Export the whole world", "Put the model chart (or the combo) on the map for a high resolution picture.");
            return;
        }
        // the models' grids (a download the first time), then the pixels
        std::vector<WorldRender::Source> sources;
        {
            QEventLoop loop;
            status("reading the models' fields ...");
            new FutureVoid{this, [&] { sources = WorldRender::loadSources(chart, models, when); }, [&loop] { loop.quit(); }};
            loop.exec();
        }
        if (sources.empty()) {
            QMessageBox::warning(this, "Export the whole world", "No model has this chart for that time.");
            return;
        }
        vortexNumbers = {};
        {   // the numbers of the vortex (the first source is the coarse global model: the whole circle of latitude is in it)
            const double sign = projection == GlobeMapView::Projection::PolarSouth ? -1.0 : 1.0;
            const auto & global = sources.front();
            if (!global.windU.empty()) {
                double sum = 0.0;
                int n = 0;
                for (double lon = -180.0; lon < 180.0; lon += 2.5) {
                    float u = global.windU.sample(lon, 60.0 * sign);
                    if (std::isnan(u)) {
                        u = global.windU.sample(lon + 360.0, 60.0 * sign);
                    }
                    if (!std::isnan(u)) {
                        sum += u;
                        n++;
                    }
                }
                if (n > 0) {
                    vortexNumbers.wind = sum / n;
                }
            }
            if (chart.find("_temp_") != string::npos && !global.grid.empty()) {   // (a temperature chart: the fill is the temperature in degrees C) the cap, each latitude weighted by the width of its circle
                double sum = 0.0, weights = 0.0;
                for (double lat = 60.0; lat <= 90.0; lat += 2.5) {
                    const double w = std::cos(lat * M_PI / 180.0);
                    for (double lon = -180.0; lon < 180.0; lon += 5.0) {
                        float t = global.grid.sample(lon, lat * sign);
                        if (std::isnan(t)) {
                            t = global.grid.sample(lon + 360.0, lat * sign);
                        }
                        if (!std::isnan(t)) {
                            sum += t * w;
                            weights += w;
                        }
                    }
                }
                if (weights > 0.0) {
                    vortexNumbers.capTemperature = sum / weights;
                }
            }
        }
        if (changeSince.isValid()) {   // the change since an earlier initial state: each model's fill minus its own fill at that time, on a scale that is white at no change
            if (changeBaseWhen != changeSince || changeBase.empty()) {
                changeBase.clear();
                QEventLoop loop;
                status("reading the initial state to compare with ...");
                new FutureVoid{this, [&] { changeBase = WorldRender::loadSources(chart, models, changeSince); }, [&loop] { loop.quit(); }};
                loop.exec();
                changeBaseWhen = changeSince;
            }
            const bool temperature = chart.find("_temp_") != string::npos;
            const double reach = temperature ? 30.0 : std::max(10.0, sources.front().ramp.stops.empty() ? 60.0 : std::abs(sources.front().ramp.stops.back().first) / 2.0);
            GfsChart::Ramp ramp;
            const std::pair<double, const char *> colors[] = {{-1.0, "#2c3e9c"}, {-2.0 / 3, "#3f74b8"}, {-1.0 / 3, "#7fb8e0"}, {-1.0 / 6, "#c5e0ef"}, {0.0, "#f5f5f5"}, {1.0 / 6, "#f8d9c0"}, {1.0 / 3, "#f0a878"}, {2.0 / 3, "#d9553a"}, {1.0, "#8e1f1f"}};
            for (const auto& [fraction, color] : colors) {
                ramp.stops.push_back({fraction * reach, QColor{color}});
            }
            for (auto& source : sources) {
                const WorldRender::Source * base = nullptr;
                for (const auto& candidate : changeBase) {
                    if (candidate.model == source.model) {
                        base = &candidate;
                    }
                }
                if (base == nullptr || base->grid.empty()) {
                    source.grid = {};
                    continue;
                }
                auto& g = source.grid;
                for (int row = 0; row < g.rows; row++) {
                    for (int column = 0; column < g.columns; column++) {
                        const double lon = g.lon0 + column * g.step, lat = g.lat0 - row * g.step;
                        float then = base->grid.sample(lon, lat);
                        if (std::isnan(then)) {
                            then = base->grid.sample(lon + 360.0, lat);
                        }
                        float& value = g.values[static_cast<size_t>(row) * static_cast<size_t>(g.columns) + static_cast<size_t>(column)];
                        value = std::isnan(then) ? std::nanf("") : value - then;
                    }
                }
                source.ramp = ramp;
            }
            sources.erase(std::remove_if(sources.begin(), sources.end(), [] (const auto& source) { return source.grid.empty(); }), sources.end());
            if (sources.empty()) {
                return;
            }
            changeRows.clear();
            MapLegendRow row;
            row.title = QString{"Change since %1Z (%2):"}.arg(changeSince.toUTC().toString("yyyy-MM-dd HH"), temperature ? QString{"\u00b0C"} : QString{"chart units"});
            for (const auto& [value, color] : ramp.stops) {
                row.entries.push_back({MapLegendEntry::Square, color, QString::number(value, 'f', 0)});
            }
            changeRows.push_back(row);
        }
        // another model's field over the chart (section 10 of the plan: the layer's "Another model's field ..."), for the same valid time, painted as the picture paints it
        std::vector<WorldRender::Source> overSources;
        bool fadeBase = false;
        if (const auto * layer = modelLayer(); layer != nullptr && !layer->selection().crossFill.empty()) {
            const auto cross = layer->selection().crossFill;
            const auto colon = cross.find(':');
            if (colon != string::npos) {
                const string overModel = cross.substr(0, colon), overChart = cross.substr(colon + 1);
                QEventLoop loop;
                status("reading " + overModel + "'s field ...");
                new FutureVoid{this, [&] { overSources = WorldRender::loadSources(overChart, {overModel}, when); }, [&loop] { loop.quit(); }};
                loop.exec();
                fadeBase = layer->selection().fadeFill;
                for (auto& o : overSources) {
                    o.ramp = WorldRender::overRamp(o.ramp);
                    highNote += (highNote.empty() ? "" : ", ") + o.model + " " + o.run.substr(4) + "Z F" + std::to_string(o.hour) + " (over)";
                    MapLegendRow row;
                    const auto * product = GfsChart::product(overChart, overModel);
                    row.title = QString::fromStdString(overModel + " " + (product != nullptr ? product->label : overChart) + " (over):");
                    for (const auto& [value, color] : o.ramp.stops) {
                        if (color.alpha() > 0) {
                            row.entries.push_back({MapLegendEntry::Square, color, QString::number(value, 'g', 3)});
                        }
                    }
                    crossRows.push_back(row);
                }
                if (overSources.empty()) {
                    highNote += (highNote.empty() ? "" : ", ") + overModel + " " + overChart + ": no field for this time";
                }
            }
        }
        std::atomic<int> rows{0};
        double halfW, halfH;
        GlobeMapView::extent(projection, halfW, halfH);
        const int totalRows = static_cast<int>(std::lround(width * halfH / halfW));
        {
            QEventLoop loop;
            QTimer ticker;
            QObject::connect(&ticker, &QTimer::timeout, [&] { status("painting the world: " + std::to_string(rows.load() * 100 / std::max(1, totalRows)) + " %"); });
            ticker.start(500);
            new FutureVoid{this, [&] { world = WorldRender::renderWorld(sources, static_cast<int>(projection), centre, width, &rows, true, overSources.empty() ? nullptr : &overSources, fadeBase); }, [&loop] { loop.quit(); }};
            loop.exec();
        }
        for (const auto& s : sources) {
            highNote += (highNote.empty() ? "" : ", ") + s.model + " " + s.run.substr(4) + "Z F" + std::to_string(s.hour);
        }
    } else {
        deferNow = true;
        const auto skin = makeSkin(-85.0, 85.0, centre - 180.0, centre + 180.0, std::min(6000, static_cast<int>(width * 1.4)), 1300.0 / 360.0, true);   // (marks spaced as on a world map 1300 pixels wide)
        deferNow = false;
        world = GlobeMapView::projectWorld(skin, projection, centre, width);
        if (GlobeMapView::isPolar(projection)) {   // the polar tiles of the polar orbiters' layer run to the pole itself, where the world's Mercator picture stops
            for (const auto& layer : layers) {
                if (layer->enabled() && layer->id() == "satellite/polar") {
                    double halfW, halfH;
                    GlobeMapView::extent(projection, halfW, halfH);
                    const bool north = projection == GlobeMapView::Projection::PolarNorth;
                    QEventLoop loop;
                    status("reading the polar tiles ...");
                    new FutureVoid{this, [&] { static_cast<GibsLayer *>(layer.get())->fillPolar(world, north, centre, world.width() / (2.0 * halfW)); }, [&loop] { loop.quit(); }};
                    loop.exec();
                }
            }
        }
        {   // the marks (stations) upright on the projected picture, each turned to the local north
            double halfW, halfH;
            GlobeMapView::extent(projection, halfW, halfH);
            const double scale = world.width() / (2.0 * halfW);
            QPainter markPainter{&world};
            markPainter.setRenderHint(QPainter::Antialiasing);
            if (GlobeMapView::isPolar(projection) && !GlobeMapView::polarWide()) {
                QPainterPath disc;
                disc.addEllipse(QRectF{0.0, 0.0, static_cast<double>(world.width()), static_cast<double>(world.height())});
                markPainter.setClipPath(disc);
            }
            for (const auto& mark : marks) {
                double lon = mark.lon - centre;
                while (lon > 180.0) lon -= 360.0;
                while (lon < -180.0) lon += 360.0;
                double x, y, x2, y2;
                if (!GlobeMapView::forward(projection, mark.lat, lon, x, y) || !GlobeMapView::forward(projection, std::min(89.9, mark.lat + 0.5), lon, x2, y2)) {
                    continue;
                }
                const QPointF at{world.width() / 2.0 + x * scale, world.height() / 2.0 - y * scale};
                if (at.x() < 0.0 || at.y() < 0.0 || at.x() > world.width() || at.y() > world.height()) {
                    continue;
                }
                markPainter.save();
                markPainter.translate(at);
                mark.paint(markPainter, std::max(1.0, world.width() / 1500.0), std::atan2(x2 - x, y2 - y) * 180.0 / M_PI);
                markPainter.restore();
            }
        }
        marks.clear();
    }
    if (graticule) {
        QPainter linePainter{&world};
        if (GlobeMapView::isPolar(projection) && !GlobeMapView::polarWide()) {   // a circle: nothing outside it
            QPainterPath disc;
            disc.addEllipse(QRectF{0.0, 0.0, static_cast<double>(world.width()), static_cast<double>(world.height())});
            linePainter.setClipPath(disc);
        }
        GlobeMapView::drawGraticule(linePainter, projection, centre, world.width(), world.height(), std::max(1.0, world.width() / 2800.0));
    }
    // the pieces around it, as the flat export has them
    QStringList names, times, sources;
    for (const auto& layer : layers) {
        if (!layer->enabled()) {
            continue;
        }
        names << headerName(layer->path());
        if (layer->timeAware() && !layer->timeText().empty()) {
            times << QString::fromStdString(layer->timeText());
        }
        const auto source = QString::fromStdString(layer->source());
        if (!source.isEmpty() && !sources.contains(source)) {
            sources << source;
        }
    }
    vector<MapLegendRow> rows;
    for (const auto& layer : layers) {
        if (drawn(*layer)) {
            for (auto& row : layer->legend()) {
                rows.push_back(std::move(row));
            }
        }
    }
    if (!changeRows.empty()) {   // a change: its own scale instead of the chart's
        rows = changeRows;
    }
    rows.insert(rows.end(), crossRows.begin(), crossRows.end());
    const double scale = std::min(width / 1000.0, 2.6);   // the header, legend and credits keep one size on the picture whatever its width (a 16000 pixel picture does not get letters six times as large as a 2400 pixel one)
    const bool combo = std::any_of(layers.begin(), layers.end(), [] (const auto& layer) { return layer->enabled() && layer->id() == "model/combo"; });
    const int more = combo ? static_cast<int>(18 * scale) : 0;   // (a line for the models the picture rests on)
    const int header = static_cast<int>(66 * scale) + more;
    int footer = static_cast<int>(38 * scale), legendHeight = rows.empty() ? 0 : static_cast<int>(40 * scale);
    const int padBottom = static_cast<int>(8 * scale);
    const QString footerText = (highNote.empty() ? QString{} : QString::fromStdString("Runs: " + highNote + "  -  ")) + (sources.isEmpty() ? QString{} : "Data: " + shortCredits(sources).join(", ") + "  -  ") + "saved " + QDateTime::currentDateTimeUtc().toString("yyyy-MM-dd HH:mm") + " UTC  -  exported by wxqt-grib";
    // the legend as big as on the map (a unit is `scale` pixels), light on the white of the picture, and how far across it reaches
    QImage legend;
    int legendReach = 0;
    if (!rows.empty()) {
        legend = QImage(width, legendHeight, QImage::Format_ARGB32_Premultiplied);
        legend.fill(QColor{255, 255, 255});
        {
            QPainter legendPainter{&legend};
            const int unitsWide = static_cast<int>(std::lround(width / scale)), unitsHigh = std::max(1, static_cast<int>(std::lround(legendHeight / scale)));
            legendPainter.setWindow(QRect{-500, 0, unitsWide, unitsHigh});
            MapLegend::draw(legendPainter, rows, 1.0, unitsHigh - 2.0, true);
        }
        for (int x = legend.width() - 1; x >= 0 && legendReach == 0; x--) {
            for (int y = 0; y < legend.height(); y++) {
                if (legend.pixel(x, y) != qRgb(255, 255, 255)) {
                    legendReach = x + 1;
                    break;
                }
            }
        }
    }
    // with room to the right of the legend the credits go on its line (wrapped to the room); the strip is as tall as the legend or the credits, whichever is more
    const bool oneStrip = !rows.empty() && width - legendReach >= static_cast<int>(600 * scale);
    int stripHeight = legendHeight;
    if (oneStrip) {
        QFont measure;
        measure.setPixelSize(static_cast<int>(11 * scale));
        const int room = width - legendReach - 3 * padBottom;
        stripHeight = std::max(legendHeight, QFontMetrics{measure}.boundingRect(QRect{0, 0, room, 100000}, Qt::AlignLeft | Qt::TextWordWrap, footerText).height() + padBottom);
        footer = 0;
    }
    QImage image(width, header + world.height() + (oneStrip ? stripHeight : legendHeight) + footer, QImage::Format_ARGB32);
    image.fill(QColor{255, 255, 255});
    {
        QPainter painter{&image};
        QFont base{painter.font()};
        base.setPixelSize(static_cast<int>(13 * scale));
        QFont bold{base};
        bold.setBold(true);
        bold.setPixelSize(static_cast<int>(17 * scale));
        const int pad = static_cast<int>(8 * scale);
        painter.setPen(QColor{25, 25, 25});
        painter.setFont(bold);
        painter.drawText(QRect{pad, pad / 2, width - 2 * pad, static_cast<int>(24 * scale)}, Qt::AlignVCenter | Qt::AlignLeft, (projection == GlobeMapView::Projection::PolarNorth || projection == GlobeMapView::Projection::PolarSouth ? QString{} : QString{"World, "}) + GlobeMapView::projectionName(projection));
        painter.setFont(base);
        painter.setPen(QColor{60, 60, 60});
        if (combo) {   // the two models the picture rests on first, the rest as detail
            QFont strong{base};
            strong.setBold(true);
            strong.setPixelSize(static_cast<int>(15 * scale));
            painter.setFont(strong);
            painter.setPen(QColor{20, 60, 120});
            painter.drawText(QRect{pad, static_cast<int>(27 * scale), width - 2 * pad, static_cast<int>(18 * scale)}, Qt::AlignVCenter | Qt::AlignLeft, "World: GFS 25 km     North America: RRFS 3 km");
            painter.setFont(base);
            painter.setPen(QColor{60, 60, 60});
            names.removeAll(QString{"Best resolution combo (every model that has the chart, the finest on top)"});
            names.prepend("finer models where they exist");
        }
        painter.drawText(QRect{pad, static_cast<int>(27 * scale) + more, width - 2 * pad, static_cast<int>(18 * scale)}, Qt::AlignVCenter | Qt::AlignLeft, QFontMetrics{painter.font()}.elidedText(names.isEmpty() ? QString{"No layers on"} : (highNote.empty() ? names.join(", ") : QString{"The model data at its own resolution, the finest model on top (the runs are in the line below)"}), Qt::ElideRight, width - 2 * pad));
        painter.drawText(QRect{pad, static_cast<int>(45 * scale) + more, width - 2 * pad, static_cast<int>(18 * scale)}, Qt::AlignVCenter | Qt::AlignLeft, QFontMetrics{painter.font()}.elidedText(times.isEmpty() ? QString{"Valid now"} : times.join("   "), Qt::ElideRight, width - 2 * pad));
        painter.drawImage(0, header, world);
        if (!rows.empty()) {
            const int bandHeight = oneStrip ? stripHeight : legendHeight;
            painter.drawImage(0, header + world.height() + (bandHeight - legendHeight) / 2, legend);
            if (oneStrip) {   // the credits beside the legend, on its line
                QFont small{base};
                small.setPixelSize(static_cast<int>(11 * scale));
                painter.setFont(small);
                painter.setPen(QColor{100, 100, 100});
                painter.drawText(QRect{legendReach + 2 * padBottom, header + world.height(), width - legendReach - 3 * padBottom, bandHeight}, Qt::AlignVCenter | Qt::AlignLeft | Qt::TextWordWrap, footerText);
            }
        }
        if (!oneStrip) {
            const int footTop = header + world.height() + legendHeight;
            painter.fillRect(QRect{0, footTop, width, footer}, QColor{255, 255, 255});
            QFont small{base};
            small.setPixelSize(static_cast<int>(11 * scale));
            painter.setFont(small);
            painter.setPen(QColor{100, 100, 100});
            painter.drawText(QRect{pad, footTop, width - 2 * pad, footer}, Qt::AlignVCenter | Qt::AlignLeft | Qt::TextWordWrap, footerText);
        }
    }
    if (!image.save(path, "PNG")) {
        QMessageBox::warning(this, "Export the whole world", "The file could not be written: " + path);
        return;
    }
    if (!quiet) {
        ChartExport::remember(path);
        status("Saved " + path.toStdString());
    }
}

// Export: one window asks what to save (the view, the whole world, a model chart titled, a loop of its hours) and the choices that go with it (an area at full color, a lighter ACIS map behind);
// the drawing is the screen's, the question and the file name are the reusable ones (ExportDialog, ChartExport::askSave)
void MasterMapViewer::exportView() {
    const ModelChartLayer * chart = nullptr;
    for (const auto& layer : layers) {
        if (layer->id() == "model/chart" && layer->enabled()) {
            chart = static_cast<const ModelChartLayer *>(layer.get());
        }
    }
    ExportDialog ask{this, "Export", "Save what is on the map. An area at full color applies to the picture of the view and to a model chart; the lighter ACIS map to the picture of the view."};
    ask.addKind("view", "The view as it is (PNG or PDF)", "What is on the screen, with its header, legend and credits");
    ask.addKind("world", "The whole world on a world map projection", "Robinson, Equal Earth, Mollweide or the poles: nothing stretched toward the poles");
    if (chart != nullptr) {
        ask.addKind("worldhigh", "The model chart at full resolution, whole world or polar (the polar vortex)", "The model data at its own resolution on a world map or from the pole: pick Automatic (the view you have) or the North polar map in the next question");
        ask.addKind("titled", "The model chart, titled (the Model Viewer's picture)", "With its title, run and valid times, the legend and the credit");
        ask.addKind("loop", "The model chart as a loop of hours, titled", "Every hour of the run drawn so far, as a loop");
        ask.addKind("history", "The model chart's initial states from a date, as a loop (the polar vortex)", "The first hour of each run, from one date to another, on a polar or world map");
        ask.addKind("section", "The polar vortex through the season: the wind by level and time (a picture)", "The zonal-mean wind at 60 degrees, a row for each level, a column for each time: a reversal shows as the colors going down");
        ask.selectKind("titled");
    }
    {   // the areas of the NWS: the one outlined on the map is the first choice
        std::vector<std::pair<QString, QString>> areas{{"", "None (the whole picture at full color)"}};
        string problem;
        QApplication::setOverrideCursor(Qt::WaitCursor);
        for (const auto& [kind, prefix, word] : {std::tuple<string, string, string>{"cwa", "CWA:", "Office"}, {"rfc", "RFC:", "River forecast center"}, {"state", "ST:", "State"}}) {
            for (const auto& o : OfficeAreas::all(problem, kind)) {
                areas.push_back({QString::fromStdString(prefix + o.id), QString::fromStdString(word + " " + o.id + "  " + o.name)});
            }
        }
        QApplication::restoreOverrideCursor();
        ask.addOption("area", "Area at full color (the rest lighter)", areas, QString::fromStdString(officeId), {"view", "titled"});
    }
    {
        std::vector<std::pair<QString, QString>> fills{{"", "No fill"}};
        for (const auto& product : AcisClimate::products()) {
            fills.push_back({QString::fromStdString(product.id), product.label});
        }
        ask.addOption("fill", "Lighter ACIS map behind the whole picture", fills, "", {"view"});
    }
    if (ask.exec() != QDialog::Accepted) {
        return;
    }
    const auto kind = ask.kind();
    if (kind == "world") {
        exportWorld();
        return;
    }
    if (kind == "worldhigh") {
        exportWorld(true);
        return;
    }
    if (kind == "loop") {
        saveModelLoop();
        return;
    }
    if (kind == "history") {
        saveInitialStates();
        return;
    }
    if (kind == "section") {
        saveVortexSection();
        return;
    }
    setExportOffice(ask.value("area").toStdString());
    exportContextProduct = ask.value("fill").toStdString();
    struct Reset {   // (whatever was asked belongs to this one export)
        MasterMapViewer * self;
        ~Reset() { self->exportMask.clear(); self->exportMaskName.clear(); self->exportContextProduct.clear(); }
    } reset{this};
    if (kind == "titled") {
        const auto path = ChartExport::askSave(this, "Save the model chart", "model chart", "png", "PNG image (*.png)");
        if (path.isEmpty()) {
            return;
        }
        string problem;
        if (!saveModelChart(path, problem)) {
            QMessageBox::warning(this, "Export the view", QString::fromStdString(problem));
            return;
        }
        status("Saved " + path.toStdString());
        return;
    }
    QString filter;
    const auto path = ChartExport::askSave(this, "Export the view", "master map", "png", "PNG image (*.png);;PDF document (*.pdf)", &filter);
    if (path.isEmpty()) {
        return;
    }
    exportTo(path);
}

void MasterMapViewer::selectOffice(const string& id, bool zoom) {
    officeId.clear();
    officeOutline.clear();
    officeLabel.clear();
    if (!id.empty()) {
        string label;
        if (const auto * area = OfficeAreas::find(id, label)) {
            officeId = id.find(':') == string::npos ? "CWA:" + id : id;
            officeLabel = label;
            officeOutline = std::vector<QPolygonF>(area->rings.begin(), area->rings.end());
            if (zoom) {
                QRectF box;
                for (const auto& ring : officeOutline) {
                    box = box.isNull() ? ring.boundingRect() : box.united(ring.boundingRect());
                }
                const double padLon = box.width() * 0.18, padLat = box.height() * 0.18;
                mapView->showRegion(box.top() - padLat, box.bottom() + padLat, box.left() - padLon, box.right() + padLon);
            }
        }
    }
    Utility::writePref("MM_OFFICE", officeId);
    redraw();
}

void MasterMapViewer::setExportOffice(const string& id) {
    exportMask.clear();
    exportMaskName.clear();
    if (id.empty()) {
        return;
    }
    string label;
    if (const auto * area = OfficeAreas::find(id, label)) {
        exportMask = std::vector<QPolygonF>(area->rings.begin(), area->rings.end());
        exportMaskName = label;
    }
}

void MasterMapViewer::exportWithContext(const QString& path, const string& acisProduct, const string& office) {
    exportContextProduct = acisProduct;
    setExportOffice(office);
    exportTo(path);
}

void MasterMapViewer::exportTo(const QString& path) {
    if (!exportContextProduct.empty()) {   // the lighter ACIS map: read now (the first time takes a minute), then drawn under the layers
        exportContext = std::make_unique<ClimateGridLayer>();
        exportContext->configure(exportContextProduct, Utility::readPrefInt("MM_ACIS_PERIOD", 1), 55, false, true);
        exportContext->enable(*this);
        QProgressDialog wait{"Reading the ACIS stations for the lighter map...", "Skip it", 0, 0, this};
        wait.setWindowModality(Qt::WindowModal);
        wait.show();
        QEventLoop loop;
        QTimer poll;
        QObject::connect(&poll, &QTimer::timeout, &loop, [&] { if (!exportContext->working() || wait.wasCanceled()) { loop.quit(); } });
        poll.start(300);
        QTimer::singleShot(240000, &loop, &QEventLoop::quit);
        QTimer::singleShot(600, &loop, [&] { poll.start(300); });
        loop.exec();
        const bool skipped = wait.wasCanceled();   // (before it is closed: closing counts as cancelling)
        wait.close();
        if (skipped || exportContext->summary().empty()) {
            exportContext.reset();
        }
    }
    struct ClearContext {
        MasterMapViewer * self;
        ~ClearContext() { self->exportContext.reset(); self->exportContextProduct.clear(); self->exportMask.clear(); self->exportMaskName.clear(); }
    } clearContext{this};
    mapView->useLayoutSpace();   // (the layout gives the map its size, after the controls)
    auto * map = mapView->map();
    const double ratio = static_cast<double>(map->height()) / std::max(1, map->width());
    if (path.endsWith(".pdf", Qt::CaseInsensitive)) {
        const int side = map->width();
        const int heightPx = static_cast<int>((66 + 38) + side * ratio);
        QPdfWriter writer{path};
        writer.setResolution(150);
        writer.setPageSize(QPageSize{QSizeF{side * 25.4 / 96.0, heightPx * 25.4 / 96.0}, QPageSize::Millimeter});
        writer.setPageMargins(QMarginsF{0, 0, 0, 0});
        QPainter painter{&writer};
        const double factor = static_cast<double>(writer.width()) / side;
        painter.scale(factor, factor);
        paintExport(painter, side, 1.0, true);
        return;
    }
    const double scale = 2.0;
    const int side = static_cast<int>(map->width() * scale);
    QImage image{side, static_cast<int>((66 + 38) * scale + side * ratio), QImage::Format_ARGB32};
    image.fill(Qt::white);
    image.setDevicePixelRatio(1.0);
    QPainter painter{&image};
    paintExport(painter, side, scale, false);
    painter.end();
    image.save(path, "PNG");
    status("Saved " + path.toStdString());
}

void MasterMapViewer::saveState() {
    if (!keepsState) {
        return;
    }
    string ids;
    for (const auto& layer : layers) {
        if (layer->enabled()) {
            ids += (ids.empty() ? "" : ",") + layer->id();
        }
    }
    Utility::writePref("MASTERMAP_ON", ids);
}

void MasterMapViewer::applyPreset(size_t index) {
    const auto& presets = MapCatalog::presets();
    if (index >= presets.size()) {
        return;
    }
    const auto& preset = presets[index];
    building = true;
    for (const auto& layer : layers) {
        const bool want = std::find(preset.layers.begin(), preset.layers.end(), layer->id()) != preset.layers.end();
        if (auto * item = items.count(layer->id()) != 0 ? items[layer->id()] : nullptr) {
            item->setCheckState(0, want ? Qt::Checked : Qt::Unchecked);
        }
        setLayerOn(layer->id(), want);
    }
    building = false;
    if (comboView.getIndex() != static_cast<int>(index) + 1) {   // the box names the view that was applied (also when it was applied by the start of its name)
        comboView.block();
        comboView.setIndex(index + 1);
        comboView.unblock();
    }
    mapView->showRegion(preset.minLat, preset.maxLat, preset.minLon, preset.maxLon);
    updateStatus();
}

// the time bar was moved by the person: the other history screens go to that time
void MasterMapViewer::announceTime() {
    const int index = timeSlider->value();
    if (following && !applyingCursor && index >= 0 && static_cast<size_t>(index) < ticks.size()) {
        HistoryCursor::get().setTime(QDateTime::fromSecsSinceEpoch(ticks[static_cast<size_t>(index)], QTimeZone::utc()), this);
    }
}

// another history screen (or the page) moved the time: the newest frame at or before it, or the layers' own "as of"
void MasterMapViewer::followCursor(QObject * origin) {
    if (!following || origin == this) {
        return;
    }
    const auto utc = HistoryCursor::get().time();
    const long seconds = static_cast<long>(utc.toSecsSinceEpoch());
    applyingCursor = true;
    if (ticks.empty() || seconds < ticks.front() || seconds > ticks.back() + 1800) {   // outside the frames on hand: the layers look again around the new time
        for (const auto& layer : layers) {
            if (layer->enabled()) {
                layer->setAsOf(utc, *this);
            }
        }
        rebuildTicks();
    }
    if (ticks.size() > 1) {
        int index = 0;
        for (size_t i = 0; i < ticks.size(); i++) {
            if (ticks[i] <= seconds) {
                index = static_cast<int>(i);
            }
        }
        playing = false;
        playTimer.stop();
        playButton->setText("Loop");
        goTo(index);
    }
    extra = "history cursor " + utc.toString("yyyy-MM-dd HH:mm").toStdString() + "Z";
    applyingCursor = false;
    updateStatus();
}

// ---- views of your own ----
// the preference holds one view a line: name, layers (comma), region (four numbers) and the model chart's settings, tab separated

vector<MasterMapViewer::SavedView> MasterMapViewer::savedViews() const {
    vector<SavedView> out;
    const auto text = QString::fromStdString(Utility::readPref("MASTERMAP_SAVED_VIEWS", ""));
    for (const auto& line : text.split('\n', Qt::SkipEmptyParts)) {
        const auto f = line.split('\t');
        if (f.size() < 4) {
            continue;
        }
        SavedView v;
        v.name = f[0].toStdString();
        for (const auto& id : f[1].split(',', Qt::SkipEmptyParts)) {
            v.layers.push_back(id.toStdString());
        }
        const auto r = f[2].split(',');
        if (r.size() < 4) {
            continue;
        }
        v.minLat = r[0].toDouble();
        v.maxLat = r[1].toDouble();
        v.minLon = r[2].toDouble();
        v.maxLon = r[3].toDouble();
        v.model = f[3].toStdString();
        if (f.size() >= 6) {   // (views kept before there were panels have four fields)
            v.panels = f[4].toInt();
            v.panes = f[5].toStdString();
        }
        out.push_back(std::move(v));
    }
    return out;
}

void MasterMapViewer::storeViews(const vector<SavedView>& list) {
    QStringList lines;
    for (const auto& v : list) {
        QStringList ids;
        for (const auto& id : v.layers) {
            ids << QString::fromStdString(id);
        }
        lines << QString::fromStdString(v.name) + '\t' + ids.join(',') + '\t' + QString{"%1,%2,%3,%4"}.arg(v.minLat).arg(v.maxLat).arg(v.minLon).arg(v.maxLon) + '\t' + QString::fromStdString(v.model) + '\t' + QString::number(v.panels) + '\t' + QString::fromStdString(v.panes);
    }
    Utility::writePref("MASTERMAP_SAVED_VIEWS", lines.join('\n').toStdString());
    refreshViewList();
}

// the box of views: yours, then the ones that come with the program
void MasterMapViewer::refreshViewList() {
    vector<string> names{"Your layers"};
    for (const auto& preset : MapCatalog::presets()) {
        names.push_back(preset.name);
    }
    for (const auto& v : savedViews()) {
        names.push_back("* " + v.name);
    }
    comboView.block();
    comboView.setList(names);
    comboView.setIndex(0);
    comboView.unblock();
}

StarterViews::View MasterMapViewer::starterPart() const {
    StarterViews::View part;
    for (const auto& layer : layers) {
        if (layer->enabled()) {
            part.layers.push_back(layer->id());
        }
    }
    const auto topLeft = mapView->toLatLon(QPointF{0.0, 0.0});
    const auto bottomRight = mapView->toLatLon(QPointF{static_cast<double>(mapView->pixelWidth()), static_cast<double>(mapView->pixelHeight())});
    part.mapArea = GfsChart::boxId(std::max(-180.0, topLeft.second), std::max(-85.0, bottomRight.first), std::min(180.0, bottomRight.second), std::min(85.0, topLeft.first));
    return part;
}

// the plume of a place: of the model of the chart on the map
void MasterMapViewer::openPlume(double lat, double lon) {
    QString modelId = "gefs";
    for (const auto& layer : layers) {
        if (layer->id() == "model/chart" && layer->enabled()) {
            const auto& name = static_cast<ModelChartLayer *>(layer.get())->modelName();
            modelId = name == "CFS" ? "cfs" : name.compare(0, 4, "GEFS") == 0 ? "gefs" : "gfs";
        }
    }
    new CfsPlumeViewer{this, lat, lon > 180.0 ? lon - 360.0 : lon, modelId};
}

void MasterMapViewer::openSection(MrmsSection::Point start, MrmsSection::Point end) {
    sectionStart = start;
    sectionEnd = end;
    const int mine = ++sectionCount;
    auto * viewer = new MrmsSectionViewer{this, start, end};
    // the line goes with its window; an older window's closing leaves a newer line alone
    QObject::connect(viewer, &QObject::destroyed, &sectionWatch, [this, mine] {
        if (mine == sectionCount) {
            sectionStart.reset();
            sectionEnd.reset();
            redraw();
        }
    });
    status("cross section: A to B, in its own window");
    redraw();
}

std::optional<MapMarks::Handle> MasterMapViewer::markAt(const QPointF& at) const {
    const auto pixels = mapView->inPane(at);
    const auto [lat, lon] = mapView->toLatLon(pixels);
    const auto [lat2, lon2] = mapView->toLatLon(pixels + QPointF{12.0, 0.0});   // 12 screen pixels about there
    const MapMeasure::Point here{lat, lon, 0};
    return MapMarks::near(pins, here, MapMeasure::kilometers(here, {lat2, lon2, 0}));
}

bool MasterMapViewer::markMouse(QEvent * event) {
    const auto type = event->type();
    if (type != QEvent::MouseButtonPress && type != QEvent::MouseMove && type != QEvent::MouseButtonRelease) {
        return false;
    }
    const auto * mouse = static_cast<QMouseEvent *>(event);
    if (type == QEvent::MouseButtonPress) {
        if (mouse->button() != Qt::LeftButton || pins.empty() || globeOn) {
            return false;
        }
        dragged = markAt(mouse->position());
        return dragged.has_value();   // the press is the mark's: the map does not pan
    }
    if (!dragged) {
        return false;
    }
    if (type == QEvent::MouseMove) {
        const auto [lat, lon] = mapView->toLatLon(mapView->inPane(mouse->position()));
        MapMarks::move(pins, *dragged, {lat, lon, 0});
        redraw();
        return true;
    }
    dragged.reset();
    storeMarks();
    return true;
}

void MasterMapViewer::storeMarks() {
    Utility::writePref("MASTERMAP_MARKS", MapMarks::toText(pins).toStdString());
}

// what the right-click menu has for points and baselines: on an end of one, what can be done with it; anywhere else, a new one of each
void MasterMapViewer::markMenu(QMenu * menu) {
    if (const auto on = markAt(rightAt); on && on->mark < pins.size()) {
        const auto mark = pins[on->mark];
        const auto name = mark.name();
        if (mark.line) {
            menu->addAction(name + ": " + MapMeasure::describe(mark.a, mark.b, DisplayUnits::us()))->setEnabled(false);
            QObject::connect(menu->addAction("Model cross section along it"), &QAction::triggered, this, [this, mark] {
                auto * chart = modelLayer();
                if (chart == nullptr || !chart->enabled()) {
                    status("switch a model chart on first: the cross section uses its model, run and hour");
                    return;
                }
                string why;
                if (!chart->openSection(this, mark.a.lat, mark.a.lon, mark.b.lat, mark.b.lon, why)) {
                    status(why);
                }
            });
            QObject::connect(menu->addAction("Radar cross section along it"), &QAction::triggered, this, [this, mark] { openSection({mark.a.lat, mark.a.lon}, {mark.b.lat, mark.b.lon}); });
        } else {
            QObject::connect(menu->addAction("Range rings round " + name), &QAction::triggered, this, [this, mark] {
                ringCenter = mark.a;
                redraw();
            });
        }
        QObject::connect(menu->addAction("Delete " + name), &QAction::triggered, this, [this, mark] {
            pins.erase(std::remove_if(pins.begin(), pins.end(), [&mark] (const MapMarks::Mark& m) { return m.line == mark.line && m.letter == mark.letter; }), pins.end());
            storeMarks();
            redraw();
        });
    } else {
        const auto pixels = mapView->inPane(rightAt);
        QObject::connect(menu->addAction("New point here"), &QAction::triggered, this, [this, pixels] { newMark(false, pixels); });
        QObject::connect(menu->addAction("New baseline here (drag its ends)"), &QAction::triggered, this, [this, pixels] { newMark(true, pixels); });
    }
    menu->addSeparator();
}

// a point at the place, or a baseline across a quarter of the view with its middle there
void MasterMapViewer::newMark(bool line, const QPointF& panePixels) {
    const QPointF half{line ? mapView->pixelWidth() / 8.0 : 0.0, 0.0};
    const auto [lat, lon] = mapView->toLatLon(panePixels - half);
    const auto [lat2, lon2] = mapView->toLatLon(panePixels + half);
    if (!MapMarks::add(pins, line, {lat, lon, 0}, {lat2, lon2, 0})) {
        status("all ten are in use: delete one first");
        return;
    }
    storeMarks();
    status("drag it with the mouse; right click an end for what to do with it");
    redraw();
}

// a right click on the map: what there is for that place
void MasterMapViewer::pointMenu(double lat, double lon) {
    auto * menu = new QMenu{this};
    menu->setAttribute(Qt::WA_DeleteOnClose);
    menu->addSection(QString::number(lat, 'f', 2) + ", " + QString::number(lon, 'f', 2));
    QObject::connect(menu->addAction("Forecast for this point"), &QAction::triggered, this, [this, lat, lon] {
        ForecastPointViewer::openAt(this, lat, lon, [this] (const QString& words) { status(words.toStdString()); });
    });
    QObject::connect(menu->addAction("Plume for this point"), &QAction::triggered, this, [this, lat, lon] { openPlume(lat, lon); });
    menu->addSeparator();
    markMenu(menu);
    // a radar cross section (MrmsSection): one end, then, with another right click, the other
    const double east = lon > 180.0 ? lon - 360.0 : lon;
    QObject::connect(menu->addAction("Radar cross section: start here"), &QAction::triggered, this, [this, lat, east] {
        sectionStart = {lat, east};
        sectionEnd.reset();
        sectionCount++;
        status("cross section: right click the other end");
        redraw();
    });
    if (sectionStart) {
        const auto start = *sectionStart;
        QObject::connect(menu->addAction(QString{"Radar cross section: end here (from %1, %2)"}.arg(start.lat, 0, 'f', 2).arg(start.lon, 0, 'f', 2)), &QAction::triggered, this,
                         [this, start, lat, east] {
            openSection(start, {lat, east});
        });
        QObject::connect(menu->addAction("Radar cross section: remove the line"), &QAction::triggered, this, [this] {
            sectionStart.reset();
            sectionEnd.reset();
            sectionCount++;
            redraw();
        });
    }
    QObject::connect(menu->addAction("Range rings here"), &QAction::triggered, this, [this, lat, east] {
        ringCenter = MapMeasure::Point{lat, east};
        redraw();
    });
    if (ringCenter) {
        QObject::connect(menu->addAction("Range rings: remove"), &QAction::triggered, this, [this] {
            ringCenter.reset();
            redraw();
        });
    }
    menu->addSeparator();
    if (mapView->split()) {
        if (const int pane = mapView->pointerPane; pane != 0 && pane != loadPane) {
            QObject::connect(menu->addAction("Load into this panel only"), &QAction::triggered, this, [this, pane] {
                loadPane = pane;
                status("layers switched on now go to this panel (marked L)");
                redraw();
            });
        }
        if (loadPane != 0) {
            QObject::connect(menu->addAction("Load into all panels"), &QAction::triggered, this, [this] {
                loadPane = 0;
                redraw();
            });
        }
    }
    for (const auto& [words, count] : {std::pair{"Single panel layout", 1}, std::pair{"Two panel layout", 2}, std::pair{"Four panel layout", 4}}) {
        if (count != mapView->panes()) {
            QObject::connect(menu->addAction(words), &QAction::triggered, this, [this, count = count] { setPanels(count); });
        }
    }
    // a measuring line (MapMeasure): its ends keep the map's time, so two ends picked at two times give a speed
    menu->addSeparator();
    const MapMeasure::Point here{lat, east, barTime()};
    QObject::connect(menu->addAction("Measure: start here"), &QAction::triggered, this, [this, here] {
        measureStart = here;
        measureEnd.reset();
        measurePlace.reset();
        status("measure: right click the other end (step the time first to get a speed)");
        redraw();
    });
    if (measureStart) {
        QObject::connect(menu->addAction("Measure: end here"), &QAction::triggered, this, [this, here] {
            if (!measureStart) {
                return;
            }
            measureEnd = here;
            measurePlace.reset();
            status(MapMeasure::describe(*measureStart, here, DisplayUnits::us()).replace('\n', "; ").toStdString());
            redraw();
        });
        const auto moving = measureEnd ? MapMeasure::motion(*measureStart, *measureEnd) : std::nullopt;
        if (moving) {
            QObject::connect(menu->addAction("Measure: when does it get here?"), &QAction::triggered, this, [this, here, moving] {
                measurePlace = here;
                status(MapMeasure::describeArrival(*moving, here, DisplayUnits::us()).toStdString());
                redraw();
            });
        }
        QObject::connect(menu->addAction("Measure: remove"), &QAction::triggered, this, [this] {
            measureStart.reset();
            measureEnd.reset();
            measurePlace.reset();
            redraw();
        });
    }
    menu->popup(QCursor::pos());
}

void MasterMapViewer::makeDataMenus() {
    dataMenus = new QMenuBar{this};
    dataMenus->setNativeMenuBar(false);
    for (const auto& name : D2dMenus::names()) {
        auto * menu = dataMenus->addMenu(QString::fromStdString(name));
        // made again each time it opens, so that the ticks are the layers' own
        QObject::connect(menu, &QMenu::aboutToShow, this, [this, menu, name] {
            menu->clear();
            std::vector<MapLayer *> mine;
            std::vector<std::string> titles;   // the titles in the order their layers come
            for (const auto& layer : layers) {
                if (D2dMenus::menuOf(layer->id()) != name) {
                    continue;
                }
                mine.push_back(layer.get());
                if (const auto title = D2dMenus::sectionOf(layer->id()); std::find(titles.begin(), titles.end(), title) == titles.end()) {
                    titles.push_back(title);
                }
            }
            std::stable_sort(mine.begin(), mine.end(), [&titles] (const MapLayer * a, const MapLayer * b) {
                return std::find(titles.begin(), titles.end(), D2dMenus::sectionOf(a->id())) < std::find(titles.begin(), titles.end(), D2dMenus::sectionOf(b->id()));
            });
            std::string under = "\n";
            for (const auto * layer : mine) {
                if (const auto title = D2dMenus::sectionOf(layer->id()); title != under && !title.empty()) {
                    if (under != "\n") {
                        menu->addSeparator();
                    }
                    under = title;
                    auto * head = menu->addAction(QString::fromStdString(title));   // a title, not a choice (the style draws no words on a separator)
                    head->setEnabled(false);
                    auto font = head->font();
                    font.setBold(true);
                    head->setFont(font);
                }
                const auto path = layer->path();
                auto * action = menu->addAction(QString::fromStdString(path.substr(path.find('/') + 1)));
                action->setCheckable(true);
                action->setChecked(layer->enabled());
                const auto id = layer->id();
                QObject::connect(action, &QAction::triggered, this, [this, id] (bool on) { setLayerOn(id, on); comboView.setIndex(0); });
            }
        });
    }
    auto * tools = dataMenus->addMenu("Tools");
    for (const auto& [words, count] : {std::pair{"One panel", 1}, std::pair{"Two panels", 2}, std::pair{"Four panels", 4}}) {
        tools->addAction(words, this, [this, count = count] { setPanels(count); });
    }
    tools->addAction("Sounding at the pointer...", this, [this] { openPointSounding(); });
    tools->addAction("Globe / flat map", this, [this] { setGlobe(!globeOn); });
    tools->addAction("Export view...", this, [this] { exportView(); });
    tools->addSeparator();
    tools->addAction("Measure and cross section: right click the map")->setEnabled(false);
    tools->addAction("Remove all points and baselines", this, [this] {
        pins.clear();
        storeMarks();
        redraw();
    });
    tools->addAction("Remove the range rings", this, [this] {
        ringCenter.reset();
        redraw();
    });
    tools->addAction("Remove the measure line", this, [this] {
        measureStart.reset();
        measureEnd.reset();
        measurePlace.reset();
        redraw();
    });
    auto * sample = dataMenus->addAction("Sample");
    sample->setCheckable(true);
    sample->setToolTip("The pointer's card reads every layer at the place, as D2D's Sample");
    QObject::connect(sample, &QAction::toggled, this, [this] (bool on) {
        sampling = on;
        hoverLabel->hide();
    });
    auto * clear = dataMenus->addAction("Clear");
    clear->setToolTip("Every layer off but the background maps (Ctrl+Shift+C)");
    QObject::connect(clear, &QAction::triggered, this, [this] { clearData(); });
    dataMenus->setVisible(Utility::readPref("MASTERMAP_D2D_MENUS", AppMode::simple() ? "false" : "true") == "true");
}

void MasterMapViewer::clearData() {
    std::vector<string> off;
    for (const auto& layer : layers) {
        if (layer->enabled() && D2dMenus::menuOf(layer->id()) != "Maps") {
            off.push_back(layer->id());
        }
    }
    for (const auto& id : off) {
        setLayerOn(id, false);
    }
    comboView.setIndex(0);
    redraw();
}

// the frame keys of the AWIPS D2D screen
void MasterMapViewer::makeD2dKeys() {
    const auto key = [this] (const QKeySequence& sequence, const std::function<void()>& act) { QObject::connect(new QShortcut{sequence, this}, &QShortcut::activated, this, act); };
    key(Qt::Key_Left, [this] { stepBack->click(); });
    key(Qt::Key_Right, [this] { stepForward->click(); });
    key(Qt::CTRL | Qt::Key_Left, [this] { timeSlider->setValue(timeSlider->minimum()); });
    key(Qt::CTRL | Qt::Key_Right, [this] { timeSlider->setValue(timeSlider->maximum()); });
    key(Qt::Key_PageUp, [this] { speedCombo->setCurrentIndex(std::min(speedCombo->count() - 1, speedCombo->currentIndex() + 1)); });
    key(Qt::Key_PageDown, [this] { speedCombo->setCurrentIndex(std::max(0, speedCombo->currentIndex() - 1)); });
    key(Qt::CTRL | Qt::SHIFT | Qt::Key_C, [this] { clearData(); });
}

bool MasterMapViewer::d2dStyle() const {
    return dataMenus != nullptr && !dataMenus->isHidden();
}

void MasterMapViewer::toggleHiddenLayer(const string& id) {
    if (!hidden.erase(id)) {
        hidden.insert(id);
    }
    saveOrder();
    redraw();
    QTimer::singleShot(0, this, [this] { refreshActiveList(); });
}

void MasterMapViewer::paintStack(QPainter& painter) {
    if (exporting || !d2dStyle()) {
        return;
    }
    // top of the list: drawn on top, as in the layer panel
    std::vector<std::pair<string, QString>> rows;
    for (auto it = layers.rbegin(); it != layers.rend(); ++it) {
        const auto& layer = **it;
        if (!layer.enabled()) {
            continue;
        }
        if (const auto found = paneOf.find(layer.id()); paintPane != 0 && found != paneOf.end() && D2dMenus::paneShown(found->second, mapView->panes()) != paintPane) {
            continue;
        }
        const auto path = layer.path();
        auto name = QString::fromStdString(path.substr(path.find('/') + 1)).section(" (", 0, 0).section(':', 0, 0);
        if (const auto when = QString::fromStdString(layer.timeText()); !when.isEmpty()) {
            name += "   " + when;
        }
        rows.emplace_back(layer.id(), name);
    }
    if (rows.empty()) {
        return;
    }
    static const std::array<QColor, 6> colors{QColor{120, 255, 120}, QColor{255, 255, 110}, QColor{110, 220, 255}, QColor{255, 160, 255}, QColor{255, 180, 90}, QColor{240, 240, 240}};
    const double px = mapView->unitsPerPixel();
    painter.save();
    painter.scale(px, px);   // screen pixels from here
    QFont font = painter.font();
    font.setPixelSize(12);
    painter.setFont(font);
    const QFontMetricsF metrics{font};
    const double row = metrics.height() + 3.0;
    double width = 0.0;
    for (const auto& [id, text] : rows) {
        width = std::max(width, metrics.horizontalAdvance(text));
    }
    width = std::min(width, mapView->pixelWidth() * 0.6);
    const double bottomUnits = std::min({-250.0 + 1000.0 * mapView->pixelHeight() / std::max(1, mapView->pixelWidth()), legendTop - 2.0 * px, stampTop - 2.0 * px});
    const QRectF box{500.0 / px - width - 18.0, bottomUnits / px - row * rows.size() - 10.0, width + 12.0, row * rows.size() + 4.0};
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor{0, 0, 0, 190});
    painter.drawRoundedRect(box, 3, 3);
    for (size_t i = 0; i < rows.size(); i++) {
        const QRectF at{box.left() + 6.0, box.top() + 2.0 + row * i, width, row};
        painter.setPen(hidden.count(rows[i].first) > 0 ? QColor{110, 110, 110} : colors[i % colors.size()]);
        painter.drawText(at, Qt::AlignRight | Qt::AlignVCenter, metrics.elidedText(rows[i].second, Qt::ElideRight, width));
        stackRows.emplace_back(at.translated(500.0 / px, 250.0 / px).translated(mapView->paneOrigin(paintPane)), rows[i].first);
    }
    painter.restore();
}

string MasterMapViewer::stackAt(const QPointF& pixels) const {
    for (const auto& [box, id] : stackRows) {
        if (box.contains(pixels)) {
            return id;
        }
    }
    return {};
}

bool MasterMapViewer::canMoveInStack(const string& id, int step) const {
    std::vector<const MapLayer *> on;
    for (const auto& layer : layers) {
        if (layer->enabled()) {
            on.push_back(layer.get());
        }
    }
    for (size_t i = 0; i < on.size(); i++) {
        if (on[i]->id() == id) {
            const long other = static_cast<long>(i) + step;
            // a base picture is painted under the coastlines: it moves among its own kind only
            return other >= 0 && other < static_cast<long>(on.size()) && on[static_cast<size_t>(other)]->underCoast() == on[i]->underCoast();
        }
    }
    return false;
}

void MasterMapViewer::moveInStack(const string& id, int step) {
    if (!canMoveInStack(id, step)) {
        return;
    }
    vector<string> order;
    for (const auto& layer : layers) {
        if (layer->enabled()) {
            order.push_back(layer->id());
        }
    }
    const auto at = std::find(order.begin(), order.end(), id);
    std::iter_swap(at, at + step);
    applyOrder(order);
    saveOrder();
    redraw();
    QTimer::singleShot(0, this, [this] { refreshActiveList(); });
}

void MasterMapViewer::stackMenu(const string& id) {
    auto * menu = new QMenu{this};
    menu->setAttribute(Qt::WA_DeleteOnClose);
    menu->addAction(hidden.count(id) > 0 ? "Show" : "Hide", this, [this, id] { toggleHiddenLayer(id); });
    menu->addAction("Move up", this, [this, id] { moveInStack(id, 1); })->setEnabled(canMoveInStack(id, 1));
    menu->addAction("Move down", this, [this, id] { moveInStack(id, -1); })->setEnabled(canMoveInStack(id, -1));
    if (mapView->split()) {
        auto * panels = menu->addMenu("Panel");
        const auto found = paneOf.find(id);
        const int count = mapView->panes();
        for (int pane = 0; pane <= count; pane++) {
            static const char * const four[] = {"All", "Top left", "Top right", "Bottom left", "Bottom right"};
            static const char * const two[] = {"All", "Left", "Right"};
            auto * action = panels->addAction(count == 2 ? two[pane] : four[pane], this, [this, id, pane] { setLayerPane(id, pane); });
            action->setCheckable(true);
            action->setChecked((found == paneOf.end() ? 0 : D2dMenus::paneShown(found->second, count)) == pane);
        }
    }
    menu->addSeparator();
    menu->addAction("Unload", this, [this, id] {
        setLayerOn(id, false);
        comboView.setIndex(0);
        redraw();
    });
    menu->popup(QCursor::pos());
}

void MasterMapViewer::paintScale(QPainter& painter) {
    if (exporting || !d2dStyle()) {
        return;
    }
    const QPointF middle{mapView->pixelWidth() / 2.0, mapView->pixelHeight() / 2.0};
    const auto a = mapView->toLatLon(middle), b = mapView->toLatLon(middle + QPointF{100.0, 0.0});
    const auto bar = MapMeasure::scaleBar(MapMeasure::kilometers({a.first, a.second}, {b.first, b.second}) / 100.0, 140.0, DisplayUnits::us());
    if (bar.pixels <= 0.0) {
        return;
    }
    const double px = mapView->unitsPerPixel();
    painter.save();
    painter.scale(px, px);
    QFont font = painter.font();
    font.setPixelSize(11);
    painter.setFont(font);
    const double bottomUnits = std::min(-250.0 + 1000.0 * mapView->pixelHeight() / std::max(1, mapView->pixelWidth()), legendTop - 2.0 * px);
    const double left = -500.0 / px + 10.0, y = bottomUnits / px - 8.0;
    for (const auto& [color, wide] : {std::pair{QColor{0, 0, 0}, 4.0}, std::pair{QColor{235, 235, 235}, 2.0}}) {
        painter.setPen(QPen{color, wide});
        painter.drawLine(QPointF{left, y}, QPointF{left + bar.pixels, y});
        painter.drawLine(QPointF{left, y - 4.0}, QPointF{left, y + 4.0});
        painter.drawLine(QPointF{left + bar.pixels, y - 4.0}, QPointF{left + bar.pixels, y + 4.0});
    }
    painter.setPen(QColor{235, 235, 235});
    painter.drawText(QPointF{left + 2.0, y - 7.0}, bar.label);
    painter.restore();
}

void MasterMapViewer::paintPanels(QPainter& painter) {
    stackRows.clear();
    const auto one = [this, &painter] {
        paintMap(painter);
        paintLegend(painter);
        paintStamp(painter);
        paintStack(painter);
        paintScale(painter);
        paintCredit(painter);
    };
    if (!mapView->split()) {
        paintPane = 0;
        one();
        return;
    }
    // each panel is the whole view at half the size: the window's units are halved into its part, and what is sized in screen pixels (unitsPerPixel) keeps its size
    const int count = mapView->panes();
    const double high = 1000.0 * mapView->map()->height() / std::max(1, mapView->map()->width());   // the whole widget, in window units
    const double paneHigh = count == 4 ? high / 2.0 : high;
    const auto part = [count, paneHigh] (int pane) {
        return QRectF{-500.0 + (pane - 1) % 2 * 500.0, -250.0 + (count == 4 ? (pane - 1) / 2 * paneHigh : 0.0), 500.0, paneHigh};
    };
    // what the map widget has drawn of its own is of the one map, not of a panel
    painter.fillRect(QRectF{-501.0, -251.0, 1002.0, high + 4.0}, QColor{16, 26, 42});
    for (int pane = 1; pane <= count; pane++) {
        painter.save();
        painter.setClipRect(part(pane));
        painter.translate(part(pane).topLeft());
        painter.scale(0.5, 0.5);
        painter.translate(500.0, 250.0);
        paintPane = pane;
        one();
        paintPane = 0;
        painter.restore();
    }
    const double px = mapView->unitsPerPixel() / 2.0;   // a screen pixel, in the whole widget's units
    painter.save();
    painter.setPen(QPen{QColor{200, 210, 225}, 2.0 * px});
    painter.drawLine(QPointF{0.0, -250.0}, QPointF{0.0, -250.0 + high});
    if (count == 4) {
        painter.drawLine(QPointF{-500.0, -250.0 + high / 2.0}, QPointF{500.0, -250.0 + high / 2.0});
    }
    if (loadPane != 0 && !exporting) {   // the panel that gets what is loaded
        painter.translate(part(loadPane).topLeft());
        painter.scale(px, px);
        QFont font = painter.font();
        font.setPixelSize(22);
        font.setBold(true);
        painter.setFont(font);
        painter.setPen(QColor{255, 230, 0});
        painter.drawText(QPointF{8.0, 26.0}, "L");
    }
    painter.restore();
}

void MasterMapViewer::setPanels(int count) {
    count = count == 2 || count == 4 ? count : 1;
    if (mapView->panes() == count) {
        return;
    }
    mapView->setPanes(count);
    loadPane = 0;
    Utility::writePrefInt("MASTERMAP_PANELS", count);
    status(count > 1 ? "panels: right click one to load into it alone" : "one panel");
    redraw();
}

void MasterMapViewer::setLayerPane(const string& id, int pane) {
    if (pane == 0) {
        paneOf.erase(id);
    } else {
        paneOf[id] = pane;
    }
    savePanes();
    redraw();
}

void MasterMapViewer::savePanes() {
    Utility::writePref("MASTERMAP_PANES", D2dMenus::panesText(paneOf));
}

void MasterMapViewer::loadPanes() {
    pins = MapMarks::fromText(QString::fromStdString(Utility::readPref("MASTERMAP_MARKS", "")));
    paneOf = D2dMenus::panesFrom(Utility::readPref("MASTERMAP_PANES", ""));
    mapView->setPanes(Utility::readPrefInt("MASTERMAP_PANELS", 1));
}

void MasterMapViewer::viewsMenu() {
    QMenu menu{this};
    auto * save = menu.addAction("Keep this view...");
    auto * starter = menu.addAction("Keep as a starter view...");
    starter->setToolTip("The layers and the part of the world, as a card of the Start from... window");
    StarterViewer::addMenu(&menu, this);
    const auto kept = savedViews();
    QMenu * remove = menu.addMenu("Forget a view");
    remove->setEnabled(!kept.empty());
    for (const auto& v : kept) {
        remove->addAction(QString::fromStdString(v.name))->setData(QString::fromStdString(v.name));
    }
    const auto * chosen = menu.exec(QCursor::pos());
    if (chosen == nullptr) {
        return;   // (one of the starter views opens by itself)
    }
    if (chosen == starter) {
        StarterViewer::keep(this, starterPart());
        return;
    }
    if (chosen == save) {
        bool ok = false;
        const auto name = QInputDialog::getText(this, "Keep this view", "A name for the view:", QLineEdit::Normal, "", &ok).trimmed().toStdString();
        if (!ok || name.empty()) {
            return;
        }
        SavedView v;
        v.name = name;
        for (const auto& layer : layers) {
            if (layer->enabled()) {
                v.layers.push_back(layer->id());
            }
        }
        const auto topLeft = mapView->toLatLon(QPointF{0.0, 0.0});
        const auto bottomRight = mapView->toLatLon(QPointF{static_cast<double>(mapView->pixelWidth()), static_cast<double>(mapView->pixelHeight())});
        v.maxLat = topLeft.first;
        v.minLat = bottomRight.first;
        v.minLon = topLeft.second;
        v.maxLon = bottomRight.second;
        if (v.maxLon <= v.minLon) {   // across the date line: the longitudes as they go on
            v.maxLon += 360.0;
        }
        if (const auto * chart = modelLayer()) {
            v.model = chart->settings();
        }
        auto list = savedViews();
        list.erase(std::remove_if(list.begin(), list.end(), [&name] (const SavedView& old) { return old.name == name; }), list.end());
        list.push_back(v);
        storeViews(list);
        status("Kept the view " + name);
    } else if (chosen->data().isValid()) {
        const auto name = chosen->data().toString().toStdString();
        auto list = savedViews();
        list.erase(std::remove_if(list.begin(), list.end(), [&name] (const SavedView& old) { return old.name == name; }), list.end());
        storeViews(list);
    }
}

void MasterMapViewer::applySaved(const SavedView& v) {
    building = true;
    for (const auto& layer : layers) {
        const bool want = std::find(v.layers.begin(), v.layers.end(), layer->id()) != v.layers.end();
        if (auto * item = items.count(layer->id()) != 0 ? items[layer->id()] : nullptr) {
            item->setCheckState(0, want ? Qt::Checked : Qt::Unchecked);
        }
        if (want && layer->id() == "model/chart" && !v.model.empty()) {
            static_cast<ModelChartLayer *>(layer.get())->setSettings(v.model, *this);
        }
        setLayerOn(layer->id(), want);
    }
    building = false;
    setPanels(v.panels);
    paneOf = D2dMenus::panesFrom(v.panes);
    savePanes();
    applyOrder(v.layers);   // (kept bottom first)
    hidden.clear();
    saveOrder();
    redraw();
    QTimer::singleShot(0, this, [this] { refreshActiveList(); });
    mapView->showRegion(v.minLat, v.maxLat, v.minLon, v.maxLon);
    updateStatus();
}

// the picture of a region of the world as the layers paint it (Mercator, at a width), for the globe's skin
GlobeMapView::Skin MasterMapViewer::makeSkin(double minLat, double maxLat, double minLon, double maxLon, int width, double referencePixelsPerDegree, bool waitForLayers) {
    GlobeMapView::Skin skin;
    // the labels and marks that thin themselves (claimCell) are spaced as they would be at the reference scale, whatever the picture's size: automatic thinning
    thinning = referencePixelsPerDegree > 0.0 ? std::max(1.0, (width / std::max(1.0, maxLon - minLon)) / referencePixelsPerDegree) : 1.0;
    const auto saved = mapView->saveState();
    const bool madeBefore = makingSkin;
    makingSkin = true;
    mapView->setRenderSize(width, width);
    mapView->showRegion(minLat, maxLat, minLon, maxLon);
    const auto first = mapView->transform();
    const double mercatorSpan = MapView::mercator(std::min(85.0, maxLat)) - MapView::mercator(std::max(-85.0, minLat)), lonSpan = std::max(1.0, maxLon - minLon);
    const int height = std::clamp(static_cast<int>(std::lround(width * (std::abs(first.ay) * mercatorSpan) / (std::abs(first.ax) * lonSpan))), 256, 6000);
    mapView->setRenderSize(width, height);
    mapView->showRegion(minLat, maxLat, minLon, maxLon);
    QImage image(width, height, QImage::Format_ARGB32_Premultiplied);
    const auto paintImage = [&] {
        marks.clear();   // (a painting again hands them over again)
        image.fill(RadarPreferences::mapBackgroundColor);
        QPainter painter{&image};
        painter.setWindow(QRect{-500, -250, 1000, std::max(1, static_cast<int>(std::lround(1000.0 * height / width)))});
        paintMap(painter);
    };
    const auto anyWorking = [this] {
        for (const auto& layer : layers) {
            if (layer->enabled() && layer->working()) {
                return true;
            }
        }
        return false;
    };
    paintImage();
    // the model charts are drawn for the view on screen: a picture of the whole world waits until they have drawn the whole world
    for (int round = 0; waitForLayers && round < 12 && anyWorking(); round++) {   // (a few rounds for the models, the polar orbiters' tiles come eight at a time)
        QEventLoop loop;
        QTimer poll;
        QTimer limit;
        limit.setSingleShot(true);
        QObject::connect(&poll, &QTimer::timeout, [&] { if (!anyWorking()) { loop.quit(); } });
        QObject::connect(&limit, &QTimer::timeout, &loop, &QEventLoop::quit);
        poll.start(200);
        limit.start(180000);
        status(round == 0 ? "the models are drawing the whole world ..." : "the models are drawing the whole world (the finer ones) ...");
        loop.exec();
        paintImage();   // (the layers ask again for what the picture still lacks)
    }
    skin.image = std::move(image);
    skin.transform = mapView->transform();
    skin.state = mapView->saveState();
    skin.width = width;
    skin.height = height;
    skin.west = minLon;
    skin.east = maxLon;
    skin.south = minLat;
    skin.north = maxLat;
    mapView->setRenderSize(0, 0);
    mapView->restoreState(saved);
    makingSkin = madeBefore;
    thinning = 1.0;
    return skin;
}

// the map or the globe
void MasterMapViewer::ensurePoleCaps() {
    string chart;
    vector<string> models;
    QDateTime when;
    if (!modelSpec(chart, models, when)) {
        if (!poleCapKey.empty()) {
            poleCapKey.clear();
            globeView->setPoleCaps(QImage{}, QImage{});
        }
        return;
    }
    string key = chart + "|" + when.toString("yyyyMMddHH").toStdString();
    for (const auto& m : models) {
        key += "|" + m;
    }
    if (key == poleCapKey || poleCapBusy) {
        return;
    }
    poleCapBusy = true;
    auto north = std::make_shared<QImage>(), south = std::make_shared<QImage>();
    new FutureVoid{this, [chart, models, when, north, south] {
        const auto sources = WorldRender::loadSources(chart, models, when);
        if (sources.empty()) {
            return;
        }
        std::atomic<int> rows{0};
        GlobeMapView::setPolarFrame(GlobeMapView::poleCapReach, false);
        *north = WorldRender::renderWorld(sources, static_cast<int>(GlobeMapView::Projection::PolarNorth), 0.0, 1400, &rows);
        *south = WorldRender::renderWorld(sources, static_cast<int>(GlobeMapView::Projection::PolarSouth), 0.0, 1400, &rows);
    }, [this, key, north, south] {
        poleCapBusy = false;
        poleCapKey = key;
        globeView->setPoleCaps(*north, *south);
        ensurePoleCaps();   // the chart may have changed meanwhile
    }};
}

void MasterMapViewer::globeHoverProbe() {
    if (!globeOn) {
        std::fprintf(stderr, "GLOBEHOVER: the globe is not on\n");
        return;
    }
    // a grid of points over the middle of the globe: how many say something, and the first of them
    int tried = 0, said = 0;
    QString first;
    for (int row = 0; row < 25; row++) {
        for (int column = 0; column < 25; column++) {
            const QPointF at{globeView->width() * (0.15 + 0.7 * column / 24.0), globeView->height() * (0.15 + 0.7 * row / 24.0)};
            QToolTip::hideText();
            QMouseEvent move{QEvent::MouseMove, at, globeView->mapToGlobal(at), Qt::NoButton, Qt::NoButton, Qt::NoModifier};
            QApplication::sendEvent(globeView, &move);
            tried++;
            if (const auto text = QToolTip::text(); !text.isEmpty()) {
                said++;
                if (first.isEmpty()) {
                    first = text;
                }
            }
        }
    }
    std::fprintf(stderr, "GLOBEHOVER: %d of %d points said something; first: [%s]\n", said, tried, first.replace("\n", " | ").toStdString().c_str());
}

void MasterMapViewer::setGlobe(bool on) {
    globeOn = on;
    buttonGlobe.getView()->setText(on ? "Flat map" : "Globe");
    mapView->map()->setVisible(!on);
    globeView->setVisible(on);
    if (!on) {
        redraw();
        return;
    }
    const auto middle = mapView->toLatLon(QPointF{mapView->pixelWidth() / 2.0, mapView->pixelHeight() / 2.0});
    globeView->makeSkin = [this] (double a, double b, double c, double d, int w, double reference) { ensurePoleCaps(); return makeSkin(a, b, c, d, w, reference); };
    globeView->pick = [this] (const GlobeMapView::Skin& skin, double lat, double lon) {
        const auto saved = mapView->saveState();
        mapView->restoreState(skin.state);
        mapView->setRenderSize(skin.width, skin.height);
        double lonSkin = lon;
        const double centre = (skin.west + skin.east) / 2.0;
        while (lonSkin - centre > 180.0) {
            lonSkin -= 360.0;
        }
        while (lonSkin - centre < -180.0) {
            lonSkin += 360.0;
        }
        const auto hit = bestHit(mapView->toPixels(lat, lonSkin));
        mapView->setRenderSize(0, 0);
        mapView->restoreState(saved);
        return hit;
    };
    globeView->paintLegend = [this] (QPainter& painter, int width, int height) {
        if (!legendCheck->isChecked()) {
            return;
        }
        vector<MapLegendRow> rows;
        for (const auto& layer : layers) {
            if (drawn(*layer)) {
                for (auto& row : layer->legend()) {
                    rows.push_back(std::move(row));
                }
            }
        }
        if (rows.empty()) {
            return;
        }
        QImage image(width, height, QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::transparent);
        {
            QPainter legendPainter{&image};
            legendPainter.setWindow(QRect{-500, -250, 1000, std::max(1, static_cast<int>(std::lround(1000.0 * height / width)))});
            MapLegend::draw(legendPainter, rows, 1000.0 / std::max(1, width), -250.0 + 1000.0 * height / std::max(1, width) - 2.0);
        }
        painter.drawImage(0, 0, image);
    };
    globeView->setCenter(middle.first, middle.second);
}

void MasterMapViewer::openCompare() {
    const auto top = mapView->toLatLon(QPointF{mapView->pixelWidth() / 2.0, 0.0});
    const auto bottom = mapView->toLatLon(QPointF{mapView->pixelWidth() / 2.0, static_cast<double>(mapView->pixelHeight())});
    const auto middle = mapView->toLatLon(QPointF{mapView->pixelWidth() / 2.0, mapView->pixelHeight() / 2.0});
    // the view's height in kilometers, as openAt's radius takes it (it shows 2.4 radii tall)
    const double km = std::max(100.0, std::abs(top.first - bottom.first) * 111.0 / 2.4);
    const auto * chart = modelLayer();
    auto when = chart != nullptr ? chart->validTime() : QDateTime{};
    if (!when.isValid()) {
        when = timePick->dateTime().toUTC();
    }
    auto * other = new MasterMapViewer{this};
    other->openAt(when, middle.first, middle.second, km, {"model/chart"});
    // side by side: this window takes the left half of its screen, the other the right half
    if (const auto * screen = this->screen()) {
        const auto area = screen->availableGeometry();
        showNormal();
        setGeometry(area.left(), area.top() + 30, area.width() / 2, area.height() - 40);
        other->setGeometry(area.left() + area.width() / 2, area.top() + 30, area.width() / 2, area.height() - 40);
    }
}

void MasterMapViewer::chooseArea() {
    std::vector<ProductPicker::Entry> entries;
    const auto places = Location::getListLatLons();
    const auto names = Location::listOfNames();
    const double km = std::clamp(Utility::readPrefInt("MODEL_LOCAL_KM", 600), 100, 5000);
    for (size_t i = 0; i < places.size(); i++) {
        const string name = i < names.size() && !names[i].empty() ? names[i] : string{"Saved location"};
        entries.push_back({GfsChart::localId(places[i].lat(), places[i].lon(), km, name), name + ", " + std::to_string(static_cast<int>(km)) + " km square", "Around a saved location"});
    }
    for (const auto& sector : GfsChart::sectors()) {
        entries.push_back({sector.id, sector.id, ProductPicker::sectorGroup(sector.id)});
    }
    {   // the areas of the National Weather Service: forecast offices, river forecast centers, states. Choosing one goes to it and outlines it (the map stays browsable; an export can veil what is outside it)
        QApplication::setOverrideCursor(Qt::WaitCursor);
        bool any = false;
        for (const auto& [kind, prefix, group] : {std::tuple<string, string, string>{"cwa", "CWA:", "NWS forecast offices"}, {"rfc", "RFC:", "River forecast centers"}, {"state", "ST:", "States (outline)"}}) {
            string problem;
            for (const auto& o : OfficeAreas::all(problem, kind)) {
                entries.push_back({prefix + o.id, o.id + "  " + o.name, group});
                any = true;
            }
        }
        QApplication::restoreOverrideCursor();
        if (any) {
            entries.push_back({"CWA:", "No area outline", "NWS forecast offices"});
        }
    }
    static const std::vector<string> order{"Around a saved location", "United States", "North America and the Caribbean", "Continents", "Oceans", "World and poles", "NWS forecast offices", "River forecast centers", "States (outline)", "Other"};
    ChartPickers::sortByGroup(entries, order);
    auto * picker = new ProductPicker{this, "areas", entries, "", {}, {}, {}};
    picker->setAttribute(Qt::WA_DeleteOnClose);
    picker->setWording("areas", "Show this area");
    picker->resize(360, 560);
    picker->onPick = [this] (const string& id) {
        double lat = 0, lon = 0, size = 0;
        string name;
        if (id.compare(0, 4, "CWA:") == 0 || id.compare(0, 4, "RFC:") == 0 || id.compare(0, 3, "ST:") == 0) {
            selectOffice(id == "CWA:" ? string{} : id, true);
            return;
        }
        if (GfsChart::parseLocalId(id, lat, lon, size, name)) {
            const double degrees = size / 111.0 / 2.0;
            const double lonDegrees = degrees / std::max(0.2, std::cos(lat * 3.14159265358979 / 180.0));
            mapView->showRegion(lat - degrees, lat + degrees, lon - lonDegrees, lon + lonDegrees);
        } else if (const auto * sector = GfsChart::sector(id)) {
            mapView->showRegion(sector->south, sector->north, sector->west, sector->east);
        }
        redraw();
    };
    picker->show();
}

bool MasterMapViewer::pointFor(double& lat, double& lon) const {
    lat = pointerLat;
    lon = pointerLon;
    if (!havePointer) {   // no pointer yet: the middle of the map
        const auto middle = mapView->toLatLon(QPointF{mapView->pixelWidth() / 2.0, mapView->pixelHeight() / 2.0});
        lat = middle.first;
        lon = middle.second;
    }
    return havePointer;
}

ChartSelection MasterMapViewer::modelSelection() const {
    const auto * chart = modelLayer();
    if (chart == nullptr) {
        return ChartSelection{"", ""};
    }
    auto selection = chart->selection();
    const auto middle = mapView->toLatLon(QPointF{mapView->pixelWidth() / 2.0, mapView->pixelHeight() / 2.0});
    const auto west = mapView->toLatLon(QPointF{0.0, mapView->pixelHeight() / 2.0}), east = mapView->toLatLon(QPointF{static_cast<double>(mapView->pixelWidth()), mapView->pixelHeight() / 2.0});
    double degrees = std::fabs(east.second - west.second);
    degrees = degrees > 180.0 ? 360.0 - degrees : degrees;
    const double km = std::clamp(degrees * 111.0 * std::cos(middle.first * 3.14159265358979 / 180.0), 300.0, 5000.0);
    selection.sector = GfsChart::localId(middle.first, middle.second, std::round(km / 100.0) * 100.0, "the map's view");
    return selection;
}

ModelChartLayer * MasterMapViewer::modelLayer() const {
    for (const auto& layer : layers) {
        if (layer->id() == "model/chart" && layer->enabled()) {
            return static_cast<ModelChartLayer *>(layer.get());
        }
    }
    return nullptr;
}

MasterMapViewer * MasterMapViewer::openModels(Window * parent, const string& modelWanted, const string& paramWanted, const string& sectorWanted, const QDateTime& valid, const ChartSelection& chosen) {
    // the choices the model page kept (its thumbnail on the home screen says what they are) are the starting point
    string model = modelWanted.empty() ? Utility::readPref("NCEP", Utility::readPref("MM_MODELCHART_MODEL", "GFS")) : modelWanted;
    if (GfsModels::find(model) == nullptr || !GfsRender::drawsModel(model)) {
        model = "GFS";
    }
    string param = paramWanted;
    if (param.empty()) {
        const auto last = Utility::readPref("MODELNCEPPARAMLASTUSED", "");
        param = GfsChart::product(last, model) != nullptr ? last : (model == Utility::readPref("MM_MODELCHART_MODEL", "GFS") ? Utility::readPref("MM_MODELCHART_PARAM", "500_wnd_ht") : string{});
    }
    if (GfsChart::product(param, model) == nullptr) {
        param.clear();
        for (const auto& product : GfsChart::products()) {
            if (product.source == model && !product.id.empty() && product.id.compare(0, 4, "gen~") != 0) {
                param = product.id;
                break;
            }
        }
    }
    Utility::writePref("MM_MODELCHART_MODEL", model);
    if (!param.empty()) {
        Utility::writePref("MM_MODELCHART_PARAM", param);
    }
    // the chart as the screen it comes from has it (its ticked lines, the other models' lines, a member, standard deviations, a change or a maximum), when it is that model's and chart's
    const bool whole = chosen.model == model && chosen.param == param && chosen.usable();
    Utility::writePref("MM_MODELCHART_OVERLAYS", whole ? ChartSelection::joinList(chosen.overlays) : string{});
    Utility::writePref("MM_MODELCHART_OVERLAYMODELS", whole ? ChartSelection::joinList(chosen.overlayModels) : string{});
    Utility::writePref("MM_MODELCHART_CROSS", whole ? chosen.crossFill : string{});
    Utility::writePref("MM_MODELCHART_CROSSFADE", whole && chosen.fadeFill ? "1" : "");
    auto * map = new MasterMapViewer{parent};
    map->onlyLayer("model/chart");
    if (auto * chart = map->modelLayer(); whole && chart != nullptr) {
        chart->apply(chosen, *map);
    }
    string sector = sectorWanted.empty() ? Utility::readPref("MODELNCEPSECTORLASTUSED", "CONUS") : sectorWanted;
    double lat = 0, lon = 0, km = 0;
    string name;
    if (GfsChart::parseLocalId(sector, lat, lon, km, name)) {
        const double degrees = km / 111.0 / 2.0;
        const double lonDegrees = degrees / std::max(0.2, std::cos(lat * 3.14159265358979 / 180.0));
        map->mapView->showRegion(lat - degrees, lat + degrees, lon - lonDegrees, lon + lonDegrees);
    } else if (sector == "NPOLE" || sector == "SPOLE") {   // the polar views (the polar vortex): the globe over the pole, out to 30 degrees, 0 degrees down as the model screen's polar pictures
        const bool north = sector == "NPOLE";
        map->mapView->showRegion(north ? 30.0 : -85.0, north ? 85.0 : -30.0, -180.0, 180.0);
        map->setGlobe(true);
        map->globeView->showAt(north ? 90.0 : -90.0, 0.0, 0.92 / std::sin(60.0 * 3.14159265358979 / 180.0));
    } else if (const auto * found = GfsChart::sector(sector)) {
        map->mapView->showRegion(found->south, found->north, found->west, found->east);
    } else {
        map->mapView->showRegion(20.0, 55.0, -130.0, -60.0);
    }
    if (valid.isValid()) {
        map->jumpTo(valid.toUTC());
    }
    return map;
}

MasterMapViewer * MasterMapViewer::openRadar(Window * parent) {
    auto * map = new MasterMapViewer{parent};
    const auto here = Location::getLatLonCurrent();
    map->openAt(QDateTime::currentDateTimeUtc(), here.lat(), here.lon(), 250.0, {"radar/mrms", "severe/warnings", "severe/mcd", "severe/mpd"}, true);   // live: the layers follow the newest data and refresh by themselves
    return map;
}

MasterMapViewer * MasterMapViewer::openLayers(Window * parent, const vector<string>& layerIds, const string& area) {
    auto * map = new MasterMapViewer{parent};
    map->keepsState = false;
    double lat = 0, lon = 0, km = 0;
    string name;
    const bool local = GfsChart::parseLocalId(area, lat, lon, km, name);
    map->openAt(QDateTime::currentDateTimeUtc(), local ? lat : 38.0, local ? lon : -97.0, local ? km / 2.0 : 1500.0, layerIds, true);
    GfsChart::Sector box;
    if (const auto * found = local ? nullptr : GfsChart::parseBoxId(area, box) ? &box : GfsChart::sector(area)) {
        map->mapView->showRegion(found->south, found->north, found->west, found->east);
    }
    return map;
}

void MasterMapViewer::openAt(const QDateTime& utc, double lat, double lon, double radiusKm, const vector<string>& layerIds, bool liveView) {
    following = true;
    building = true;
    for (const auto& layer : layers) {
        const bool want = std::find(layerIds.begin(), layerIds.end(), layer->id()) != layerIds.end();
        if (auto * item = items.count(layer->id()) != 0 ? items[layer->id()] : nullptr) {
            item->setCheckState(0, want ? Qt::Checked : Qt::Unchecked);
        }
        setLayerOn(layer->id(), want);
    }
    building = false;
    for (const auto& layer : layers) {
        if (layer->enabled() && !liveView) {   // a live screen keeps no "as of": a layer pinned to a time never looks for newer data
            layer->setAsOf(utc, *this);
        }
    }
    const double degrees = std::max(0.5, radiusKm / 111.0);
    const double lonDegrees = degrees / std::max(0.2, std::cos(lat * 3.14159265358979 / 180.0));
    mapView->showRegion(lat - degrees * 1.2, lat + degrees * 1.2, lon - lonDegrees * 1.6, lon + lonDegrees * 1.6);
    if (liveView) {
        rebuildTicks();
        updateStatus();
        return;
    }
    timePick->setDateTime(utc.toUTC());
    extra = "as of " + utc.toUTC().toString("yyyy-MM-dd HH:mm").toStdString() + "Z";
    updateStatus();
    setTitle("Master map - " + extra);
}

void MasterMapViewer::showSystem(const string& atcfId) {
    if (auto * spaghetti = dynamic_cast<EnsembleSpaghettiLayer *>(layerOf("tropical/spaghetti"))) {
        spaghetti->showSystem(atcfId);
        mapView->map()->update();
    }
}

void MasterMapViewer::onlyLayer(const string& id) {
    building = true;
    for (const auto& layer : layers) {
        const bool want = layer->id() == id;
        if (auto * item = items.count(layer->id()) != 0 ? items[layer->id()] : nullptr) {
            item->setCheckState(0, want ? Qt::Checked : Qt::Unchecked);
        }
        setLayerOn(layer->id(), want);
    }
    building = false;
    updateStatus();
}

void MasterMapViewer::updateStatus() {
    string text;
    for (const auto& layer : layers) {
        if (layer->enabled() && !layer->summary().empty()) {
            text += (text.empty() ? "" : "   -   ") + layer->summary();
        }
    }
    if (!extra.empty()) {
        text += (text.empty() ? "" : "   -   ") + extra;
    }
    textStatus.setText(text.empty() ? string{"Switch layers on in the tree"} : text);
    textStatus.getView()->setToolTip(QString::fromStdString(text));
    // what layers did to the choices made (amber, in the side panel)
    string notices;
    for (const auto& layer : layers) {
        if (layer->enabled() && !layer->notice().empty()) {
            notices += (notices.empty() ? "" : "\n") + layer->notice();
        }
    }
    if (noticeLabel != nullptr) {
        noticeLabel->setText(QString::fromStdString(notices));
        noticeLabel->setVisible(!notices.empty());
    }
}

void MasterMapViewer::tick() {
    const auto now = std::time(nullptr);
    for (auto& layer : layers) {
        const int every = layer->refreshSeconds();
        if (layer->enabled() && every > 0 && now - refreshed[layer->id()] >= every) {
            refreshed[layer->id()] = now;
            layer->refresh(*this);
        }
    }
}

bool MasterMapViewer::claimCell(const QPointF& pixels, double spacing) {
    spacing *= thinning;   // a picture made for the globe or an export is finer than the screen: the marks keep the spacing, in degrees, they have on screen
    // the patches are fixed to the map, not to the screen (they are counted from where latitude 0, longitude 0 falls), so that dragging the map does not change which mark of a
    // patch is the one drawn; each copy of the world has its own, and two spacings share nothing
    const QPointF zero = mapView->transform()(0.0, 0.0);
    const double px = mapView->unitsPerPixel();
    const auto column = static_cast<long long>(std::floor((pixels.x() - (zero.x() + 500.0) / px) / spacing));
    const auto row = static_cast<long long>(std::floor((pixels.y() - (zero.y() + 250.0) / px) / spacing));
    return cells.insert({column, row, static_cast<long long>(spacing), mapView->worldCopyNow()}).second;
}

void MasterMapViewer::background(std::function<void()> work, std::function<void()> done) {
    new FutureVoid{this, std::move(work), [this, done = std::move(done)] {
        if (!closed) {
            done();
            updateStatus();
        }
    }};
}

// The world repeats east and west, as a web map's does: the layers and the coastlines are drawn once for each copy of the world that shows
void MasterMapViewer::paintMap(QPainter& painter) {
    QElapsedTimer whole;
    whole.start();
    paintTimes().clear();
    cells.clear();
    const auto middle = mapView->transform();
    const double a = middle(0.0, -180.0).x(), b = middle(0.0, 180.0).x();
    const double low = std::min(a, b), width = std::max(1.0, std::abs(b - a));
    const int first = std::clamp(static_cast<int>(std::ceil((-540.0 - (low + width)) / width)), -8, 8), last = std::clamp(static_cast<int>(std::floor((540.0 - low) / width)), -8, 8);
    for (int copy = first; copy <= last; copy++) {
        mapView->setWorldCopy(copy);
        paintMapCopy(painter);
    }
    mapView->setWorldCopy(0);
    if (timing()) {
        string line;
        for (const auto& [id, ms] : paintTimes()) {
            if (ms >= 1.0) {
                line += "  " + id + " " + std::to_string(std::lround(ms));
            }
        }
        std::fprintf(stderr, "maptimes %.1f s: paint %lld ms (%dx%d)%s\n", mapClock().elapsed() / 1000.0, whole.elapsed(), mapView->pixelWidth(), mapView->pixelHeight(), line.c_str());
    }
}

void MasterMapViewer::paintMapCopy(QPainter& painter) {
    const auto t = mapView->transform();
    const double px = mapView->unitsPerPixel();
    painter.setRenderHint(QPainter::Antialiasing, true);
    if (exportContext) {   // the lighter ACIS map under everything (an export only), on a pale ground so that it reads as pastel next to the layers drawn over it
        painter.save();
        painter.fillRect(QRectF{-2000.0, -2000.0, 4000.0, 6000.0}, QColor{244, 246, 250});
        exportContext->paint(painter, *this);
        painter.restore();
    }
    // the base layers first (a satellite picture), then the coastlines and borders over them
    for (auto& layer : layers) {
        if (drawn(*layer) && layer->underCoast()) {
            painter.save();
            painter.setOpacity(opacityOf(layer->id()));
            {
                QElapsedTimer one;
                one.start();
                layer->paint(painter, *this);
                if (timing()) {
                    paintTimes()[layer->id()] += one.nsecsElapsed() / 1.0e6;
                }
            }
            painter.restore();
        }
    }
    // the coastlines and borders of the world's tropics and mid-latitudes: made once as lines of longitude and Mercator latitude, which the view's pan and zoom put on the screen
    // (making the lines from the points again for each painting took 35-40 ms of it)
    const bool bordersThere = std::any_of(layers.begin(), layers.end(), [this] (const auto& layer) { return drawn(*layer) && layer->drawsBorders(); });
    if (!bordersThere) {
        struct Piece {
            QPainterPath path;
            QRectF bounds;
        };
        static const std::vector<Piece> pieces = [] {
            std::vector<Piece> made;
            for (const auto& line : Coast::borders()) {
                QPainterPath path;
                bool started = false;
                double lastLon = 0.0;
                const auto keep = [&] {
                    if (path.elementCount() > 1) {
                        made.push_back({path, path.boundingRect()});
                    }
                    path = QPainterPath{};
                };
                for (const auto& [lon, lat] : line) {
                    // a ring that is closed along the date line (Antarctica, Russia's Arctic coast) is not a coast: that edge shows as a spoke to the pole on a polar map
                    const bool dateLine = (std::abs(lon) >= 179.99 && std::abs(lastLon) >= 179.99 && (lon * lastLon > 0.0)) || std::abs(lon - lastLon) > 180.0;   // (or a coast that crosses it)
                    const QPointF p{lon, MapView::mercator(std::clamp(static_cast<double>(lat), -85.0, 85.0))};
                    if (started && !dateLine) {
                        path.lineTo(p);
                    } else {
                        keep();
                        path.moveTo(p);
                    }
                    started = true;
                    lastLon = lon;
                }
                keep();
            }
            return made;
        }();
        const QTransform onScreen{t.ax * t.zoom, 0.0, 0.0, t.ay * t.zoom, t.bx * t.zoom + t.xPos, t.by * t.zoom + t.yPos};
        const QRectF window{-500.0, -250.0, 1000.0, 1000.0 * mapView->pixelHeight() / std::max(1, mapView->pixelWidth())};
        const QRectF seen = onScreen.inverted().mapRect(window).adjusted(-0.5, -0.5, 0.5, 0.5);
        // a cosmetic pen (its width in the device's own pixels, whatever the transform) is drawn far faster than a pen of a width in map units; it is given the width
        // the line had, one screen pixel, in the device's pixels (two on a doubled screen, more in a large export)
        QPen pen{QColor{110, 125, 145}, 1.0 * px * std::sqrt(std::abs(painter.deviceTransform().determinant()))};
        pen.setCosmetic(true);
        painter.save();
        painter.setTransform(onScreen, true);
        painter.setPen(pen);
        painter.setBrush(Qt::NoBrush);
        for (const auto& piece : pieces) {
            if (piece.bounds.adjusted(-0.01, -0.01, 0.01, 0.01).intersects(seen)) {   // (widened: a line along a parallel or meridian has no height or width)
                painter.drawPath(piece.path);
            }
        }
        painter.restore();
    }
    for (auto& layer : layers) {
        if (drawn(*layer) && !layer->underCoast()) {
            painter.save();
            painter.setOpacity(opacityOf(layer->id()));
            {
                QElapsedTimer one;
                one.start();
                layer->paint(painter, *this);
                if (timing()) {
                    paintTimes()[layer->id()] += one.nsecsElapsed() / 1.0e6;
                }
            }
            painter.restore();
        }
    }
    if (sectionStart) {
        MrmsSection::drawOnMap(painter, [&t] (double lat, double lon) { return QPointF{t(lat, lon)}; }, *sectionStart, sectionEnd, px);
    }
    if (ringCenter) {
        MapMeasure::drawRings(painter, [&t] (double lat, double lon) { return QPointF{t(lat, lon)}; }, *ringCenter, DisplayUnits::us(), px);
    }
    MapMarks::draw(painter, [&t] (double lat, double lon) { return QPointF{t(lat, lon)}; }, pins, px);
    if (measureStart) {
        MapMeasure::drawOnMap(painter, [&t] (double lat, double lon) { return QPointF{t(lat, lon)}; }, *measureStart, measureEnd, measurePlace, DisplayUnits::us(), px);
    }
    if (!officeOutline.empty() && exportMask.empty()) {   // the forecast office chosen in the area list: its outline only, so the map can still be browsed
        QPainterPath outline;
        for (const auto& ring : officeOutline) {
            QPolygonF shape;
            for (const auto& point : ring) {
                shape << t(point.y(), point.x());
            }
            outline.addPolygon(shape);
            outline.closeSubpath();
        }
        painter.save();
        painter.setBrush(Qt::NoBrush);
        painter.setPen(QPen{QColor{255, 255, 255, 200}, 4.0 * px});
        painter.drawPath(outline);
        painter.setPen(QPen{QColor{20, 20, 30}, 2.0 * px});
        painter.drawPath(outline);
        painter.restore();
    }
    if (!exportMask.empty()) {   // the forecast office's area at full color: a pale veil over everything outside it, and its outline
        QPainterPath inside;
        for (const auto& ring : exportMask) {
            QPolygonF shape;
            for (const auto& point : ring) {
                shape << t(point.y(), point.x());
            }
            inside.addPolygon(shape);
            inside.closeSubpath();
        }
        QPainterPath everything;
        everything.addRect(QRectF{-3000.0, -3000.0, 6000.0, 8000.0});
        painter.save();
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor{250, 250, 252, 150});
        painter.drawPath(everything.subtracted(inside));
        painter.setBrush(Qt::NoBrush);
        painter.setPen(QPen{QColor{30, 30, 40}, 2.0 * px});
        painter.drawPath(inside);
        painter.restore();
    }
}

void MasterMapViewer::paintLegend(QPainter& painter) {
    legendTop = 1e9;
    if (!legendCheck->isChecked()) {
        return;
    }
    vector<MapLegendRow> rows;
    for (const auto& layer : layers) {
        if (drawn(*layer)) {
            for (auto& row : layer->legend()) {
                rows.push_back(std::move(row));
            }
        }
    }
    if (exportContext) {   // the lighter ACIS map under the picture says what its colors are
        for (auto& row : exportContext->legend()) {
            row.title = "Behind (lighter): " + row.title;
            rows.push_back(std::move(row));
        }
    }
    const double top = MapLegend::draw(painter, rows, mapView->unitsPerPixel(), -250.0 + 1000.0 * mapView->pixelHeight() / std::max(1, mapView->pixelWidth()) - 2.0);
    if (!rows.empty()) {
        legendTop = top;
    }
}

// one line for each layer that has a time on show (the satellite picture and the day it is of, the radar scan, the forecast hour): "when is this" without looking in the side panel; bottom right, by the time line
void MasterMapViewer::paintStamp(QPainter& painter) {
    if (exporting) {
        return;
    }
    QStringList lines;
    for (const auto& layer : layers) {
        if (layer->enabled() && !layer->timeText().empty()) {   // (a layer that is not on the time bar may still say its time: the EUMETSAT pictures)
            lines << QString::fromStdString(layer->timeText());
        }
    }
    stampTop = 1e9;
    if (lines.isEmpty() || d2dStyle()) {   // (the resource stack says the times)
        stampBottom = 0;
        return;
    }
    const double px = mapView->unitsPerPixel();
    painter.save();
    QFont font = painter.font();
    font.setPixelSize(11);
    painter.scale(px, px);   // text in screen pixels from here: the window units are `px` to a pixel
    painter.setFont(font);
    const QFontMetrics metrics{font};
    int width = 0;
    for (const auto& line : lines) {
        width = std::max(width, metrics.horizontalAdvance(line));
    }
    const int rowHeight = metrics.height() + 1;
    // the bottom right corner (the legend has the bottom left, the credits the top right): where the eye goes to the time line and the chart's valid time
    const double bottomUnits = std::min(-250.0 + 1000.0 * mapView->pixelHeight() / std::max(1, mapView->pixelWidth()), legendTop - 2.0 * px);   // (above the legend when there is one)
    const double boxHeight = rowHeight * lines.size() + 4.0;
    const QRectF box{500.0 / px - width - 16.0, bottomUnits / px - boxHeight - 6.0, width + 10.0, boxHeight};
    stampTop = box.top() * px;
    if (stampBottom != 0) {   // (nothing at the top left now: the Working box and the pointer's card take the corner)
        stampBottom = 0;
        QTimer::singleShot(0, this, [this] { placeWorking(); });
    }
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor{255, 255, 255, 190});
    painter.drawRoundedRect(box, 3, 3);
    painter.setPen(QColor{20, 20, 20});
    for (int i = 0; i < lines.size(); i++) {
        painter.drawText(QPointF{box.left() + 5.0, box.top() + 2.0 + rowHeight * (i + 1) - metrics.descent()}, lines[i]);
    }
    painter.restore();
}

// the credits a layer's terms ask for on the map (a background map's makers): the top right corner, on the screen and in a picture saved from it
void MasterMapViewer::paintCredit(QPainter& painter) {
    QStringList credits;
    for (const auto& layer : layers) {
        if (layer->enabled() && !layer->credit().empty()) {
            credits << QString::fromStdString(layer->credit());
        }
    }
    if (credits.isEmpty()) {
        return;
    }
    const double px = mapView->unitsPerPixel();
    painter.save();
    QFont font = painter.font();
    font.setPixelSize(11);
    painter.scale(px, px);
    painter.setFont(font);
    const QFontMetrics metrics{font};
    const QString text = credits.join("   ");
    const double width = metrics.horizontalAdvance(text) + 10.0;
    const QRectF box{500.0 / px - width - 6.0, -250.0 / px + 6.0, width, metrics.height() + 4.0};
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor{255, 255, 255, 190});
    painter.drawRoundedRect(box, 3, 3);
    painter.setPen(QColor{20, 20, 20});
    painter.drawText(box, Qt::AlignCenter, text);
    painter.restore();
}

QPointF MasterMapViewer::middleCopy(const QPointF& at) const {
    QPointF pixels = at;
    {
        const double lonRaw = mapView->toLatLonRaw(at).second;
        const int copy = static_cast<int>(std::floor((lonRaw + 180.0) / 360.0));
        if (copy != 0) {
            const auto middle = mapView->transform();
            const double signedWorld = middle(0.0, 360.0).x() - middle(0.0, 0.0).x();   // units, east to the right or not as the projection has it
            pixels.setX(at.x() - copy * signedWorld / 1000.0 * std::max(1, mapView->pixelWidth()));
        }
    }
    return pixels;
}

MapHit MasterMapViewer::bestHit(const QPointF& at) const {
    // the pointer may be over any copy of the world: the layers are asked about the same place in the middle one
    const QPointF pixels = middleCopy(at);
    MapHit best;
    QStringList under;   // what the pictures under the marks (priority below 0: radar, a model chart ...) read at the point: shown with whatever mark wins
    for (const auto& layer : layers) {
        if (!drawn(*layer)) {
            continue;
        }
        const auto hit = layer->pick(pixels, const_cast<MasterMapViewer&>(*this));
        if (!hit.valid()) {
            continue;
        }
        if (hit.priority < 0) {
            under << hit.text;
        }
        if (!best.valid() || hit.priority > best.priority || (hit.priority == best.priority && hit.distance < best.distance)) {
            best = hit;
        }
    }
    if (!under.isEmpty()) {   // the pictures first (short), then the mark's own text (a warning's can be long)
        best.text = best.priority < 0 ? under.join("\n\n") : under.join("\n") + "\n\n" + best.text;
    }
    return best;
}

QString MasterMapViewer::sampleText(const QPointF& at) const {
    const auto [lat, lon] = mapView->toLatLon(at);
    const auto pixels = middleCopy(at);
    QStringList lines{QString::number(lat, 'f', 2) + ", " + QString::number(lon, 'f', 2)};
    for (auto it = layers.rbegin(); it != layers.rend(); ++it) {   // in the order of the stack: the top one first
        const auto& layer = **it;
        if (!drawn(layer) || D2dMenus::menuOf(layer.id()) == "Maps") {
            continue;
        }
        const auto path = layer.path();
        const auto name = QString::fromStdString(path.substr(path.find('/') + 1)).section(" (", 0, 0).section(':', 0, 0).section(',', 0, 0);
        const auto hit = layer.pick(pixels, const_cast<MasterMapViewer&>(*this));
        lines << name + ": " + (hit.valid() ? hit.text.section('\n', 0, 2).replace('\n', "; ") : QString{"-"});
    }
    return lines.join('\n');
}

void MasterMapViewer::showHover(const QPointF& pixels) {
    paintPane = mapView->pointerPane;
    auto hit = bestHit(pixels);
    const auto sampled = sampling ? sampleText(pixels) : QString{};
    paintPane = 0;
    if (sampling) {
        mapView->map()->setCursor(Qt::CrossCursor);
        hoverLabel->setWordWrap(false);
        hoverLabel->setText(sampled);
        hoverLabel->adjustSize();
        placeHover();
        hoverLabel->show();
        hoverLabel->raise();
        return;
    }
    if (!hit.valid()) {
        hoverLabel->hide();
        mapView->map()->setCursor(Qt::ArrowCursor);
        return;
    }
    mapView->map()->setCursor(hit.open ? Qt::PointingHandCursor : Qt::ArrowCursor);
    hoverLabel->setWordWrap(false);
    hoverLabel->setText(hit.text + (hit.open && !hit.text.contains("(click ") ? "\n(click to open)" : ""));   // (a mark that says what a click gives is not told twice)
    hoverLabel->adjustSize();
    if (const int most = std::clamp(mapView->map()->width() - 24, 200, 460); hoverLabel->width() > most) {   // a long line wrapped to a card's width, not run across the map
        hoverLabel->setWordWrap(true);
        hoverLabel->resize(most, hoverLabel->heightForWidth(most));
    }
    placeHover();
    hoverLabel->show();
    hoverLabel->raise();
}

void MasterMapViewer::resizeEventCustom() {
    // (nothing to compute: the map takes the room the layout leaves it; the calendar and the range are on a row that wraps)
    if (timeLabel != nullptr) {
        timeLabel->setMinimumWidth(width() >= 1000 ? 180 : 40);
    }
}

// MAG's area picker, on the globe: the names of the model areas in a window; the pointer over a name (or over the globe) shows the area as a rectangle with its name and turns the globe to it,
// a click goes there: the globe turns and zooms to fit it and the flat map follows.
void MasterMapViewer::previewArea(const string& id, bool goThere) {
    const auto * sector = GfsChart::sector(id);
    if (sector == nullptr) {
        globeView->clearPreview();
        return;
    }
    if (!globeOn) {
        setGlobe(true);
    }
    globeView->setPreview(id, sector->west, sector->south, sector->east, sector->north);
    globeView->rotateTo((sector->south + sector->north) / 2.0, (sector->west + sector->east) / 2.0, goThere ? GlobeMapView::zoomFor(sector->west, sector->south, sector->east, sector->north) : -1.0);
    if (goThere) {
        mapView->showRegion(sector->south, sector->north, sector->west, sector->east);   // (the flat map is there when the globe is turned off)
        QTimer::singleShot(2500, this, [this] { globeView->clearPreview(); });
    }
}

void MasterMapViewer::showAreaPicker() {
    if (!globeOn) {
        setGlobe(true);
    }
    auto * picker = new GlobeAreaPicker{this};
    picker->onHover = [this] (const string& id) {
        id.empty() ? globeView->clearPreview() : previewArea(id, false);
    };
    const auto choose = [this] (const string& id) { previewArea(id, true); };
    picker->onPick = choose;
    // the globe itself: the area under the pointer
    std::vector<GlobeMapView::Area> areas;
    for (const auto& sector : GfsChart::sectors()) {
        if (sector.id.compare(0, 6, "LOCAL:") != 0 && sector.id != "GLOBAL") {
            areas.push_back({sector.id, sector.west, sector.south, sector.east, sector.north});
        }
    }
    globeView->setAreas(areas, choose);
    QObject::connect(picker, &QObject::destroyed, this, [this] { globeView->setAreas({}, {}); });
    picker->show();
}
