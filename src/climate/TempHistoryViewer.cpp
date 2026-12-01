// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#include "climate/TempHistoryViewer.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <thread>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPainter>
#include <QToolTip>
#include <QMouseEvent>
#include <QVBoxLayout>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QDataStream>
#include <QFileDialog>
#include <QTextStream>
#include "objects/FutureVoid.h"
#include "ui/ChartExport.h"
#include "util/PermanentCache.h"
#include "settings/Location.h"
#include "util/DisplayUnits.h"
#include "util/UtilityIO.h"
#include "ui/UiStandards.h"

namespace {
    struct YearValue {
        int year{0};
        double value{std::nan("")};   // degrees C
        int count{0};
    };
}

// the bars: one for each year
class TempHistoryChart : public QWidget {
public:
    explicit TempHistoryChart(QWidget * parent) : QWidget{parent} {
        setMouseTracking(true);
        setMinimumSize(500, 300);
    }
    std::vector<YearValue> years;
    int shown{0};              // the year asked for
    double climate{std::nan("")};   // the 1991-2020 average, degrees C
    QString title;
    std::string unit{"deg C"};   // the native unit of the values: "deg C" or "mm"
    bool total{false};       // a total (rain): the bars stand on zero and are wet or dry, not warm or cold
    void setData(std::vector<YearValue> y, int year, double clim, const QString& t, const std::string& u, bool isTotal) {
        unit = u;
        total = isTotal;
        years = std::move(y);
        shown = year;
        climate = clim;
        title = t;
        update();
    }

protected:
    QRectF plot() const { return QRectF{64.0, 34.0, width() - 84.0, height() - 74.0}; }
    void range(double& lo, double& hi) const {
        lo = 1e9;
        hi = -1e9;
        for (const auto& y : years) {
            if (!std::isnan(y.value)) {
                lo = std::min(lo, y.value);
                hi = std::max(hi, y.value);
            }
        }
        if (lo > hi) {
            lo = 0;
            hi = 1;
        }
        const double pad = std::max(total ? 0.0 : 1.0, (hi - lo) * 0.08);
        lo = total ? 0.0 : lo - pad;
        hi += pad;
    }
    void paintEvent(QPaintEvent *) override {
        QPainter p{this};
        p.setRenderHint(QPainter::Antialiasing, true);
        p.fillRect(rect(), palette().window());
        const auto r = plot();
        p.setPen(palette().text().color());
        QFont bold = p.font();
        bold.setBold(true);
        p.setFont(bold);
        p.drawText(QRectF{0, 4, double(width()), 24}, Qt::AlignCenter, title);
        p.setFont(font());
        if (years.empty()) {
            p.drawText(rect(), Qt::AlignCenter, "no data yet");
            return;
        }
        double lo, hi;
        range(lo, hi);
        const auto yOf = [&] (double c) { return r.bottom() - (c - lo) / (hi - lo) * r.height(); };
        // the axis in the program's units: the shown value is a straight function of the native one (a factor and an offset)
        const double offset = DisplayUnits::value(0.0, unit), factor = DisplayUnits::value(1.0, unit) - offset;
        const double dispLo = DisplayUnits::value(lo, unit), dispHi = DisplayUnits::value(hi, unit);
        const double rough = (dispHi - dispLo) / 5.0, power = std::pow(10.0, std::floor(std::log10(rough)));
        const double step = power * (rough > 5 * power ? 5 : rough > 2 * power ? 2 : 1);
        p.setPen(QColor{128, 128, 128, 90});
        for (double v = std::ceil(dispLo / step) * step; v <= dispHi; v += step) {
            const double c = (v - offset) / factor;
            p.drawLine(QPointF{r.left(), yOf(c)}, QPointF{r.right(), yOf(c)});
            p.setPen(palette().text().color());
            p.drawText(QRectF{0, yOf(c) - 9, r.left() - 6, 18}, Qt::AlignRight | Qt::AlignVCenter, QString::number(v, 'f', step < 1 ? 1 : 0));
            p.setPen(QColor{128, 128, 128, 90});
        }
        p.setPen(palette().text().color());
        p.drawText(QRectF{4, r.top() - 18, 120, 16}, Qt::AlignLeft, QString::fromStdString(DisplayUnits::label(unit)));
        const double barW = r.width() / years.size();
        const int first = years.front().year;
        for (size_t i = 0; i < years.size(); i++) {
            const auto& y = years[i];
            if (std::isnan(y.value)) {
                continue;
            }
            const double departure = std::isnan(climate) ? 0.0 : y.value - climate;
            QColor color;
            if (total) {   // the share of the average: dry browns, wet blues
                const double t = std::isnan(climate) || climate <= 0 ? 0.0 : std::clamp((y.value / climate - 1.0) / 0.8, -1.0, 1.0);
                color = t < 0 ? QColor::fromRgbF(0.85f, 0.65 + 0.3 * (1 + t) * 0.5, 0.35 + 0.5 * (1 + t), 1.0f) : QColor::fromRgbF(0.65 - 0.4 * t, 0.8 - 0.25 * t, 0.9f, 1.0f);
            } else {
                const double t = std::clamp(departure / 3.0, -1.0, 1.0);
                color = t < 0 ? QColor::fromRgbF(0.25 + 0.5 * (1 + t), 0.45 + 0.4 * (1 + t), 0.9f, 1.0f) : QColor::fromRgbF(0.9f, 0.6 - 0.4 * t, 0.45 - 0.3 * t, 1.0f);
            }
            const double top = yOf(y.value), base = total ? r.bottom() : std::isnan(climate) ? r.bottom() : yOf(climate);
            QRectF bar{r.left() + i * barW + barW * 0.1, std::min(top, base), barW * 0.8, std::abs(top - base)};
            p.setPen(Qt::NoPen);
            p.setBrush(color);
            p.drawRect(bar);
            if (y.year == shown) {
                p.setPen(QPen{palette().text().color(), 2.0});
                p.setBrush(Qt::NoBrush);
                p.drawRect(bar.adjusted(-1, -1, 1, 1));
            }
        }
        if (!std::isnan(climate)) {
            p.setPen(QPen{palette().text().color(), 1.2, Qt::DashLine});
            p.drawLine(QPointF{r.left(), yOf(climate)}, QPointF{r.right(), yOf(climate)});
            p.drawText(QRectF{r.left() + 4, yOf(climate) - 18, 200, 16}, Qt::AlignLeft, "1991-2020 average");
        }
        // the trend: a straight line through the years
        double sx = 0, sy = 0, sxx = 0, sxy = 0;
        int n = 0;
        for (const auto& y : years) {
            if (!std::isnan(y.value)) {
                sx += y.year;
                sy += y.value;
                sxx += double(y.year) * y.year;
                sxy += y.year * y.value;
                n++;
            }
        }
        if (n > 10) {
            const double slope = (n * sxy - sx * sy) / (n * sxx - sx * sx), icpt = (sy - slope * sx) / n;
            p.setPen(QPen{QColor{20, 20, 20}, 1.6});
            const double a = years.front().year, b = years.back().year;
            p.drawLine(QPointF{r.left() + barW * 0.5, yOf(icpt + slope * a)}, QPointF{r.right() - barW * 0.5, yOf(icpt + slope * b)});
            p.drawText(QRectF{r.right() - 330, r.top() - 18, 326, 16}, Qt::AlignRight,
                       QString{"trend %1 %2 a decade"}.arg(DisplayUnits::value(slope * 10, unit, DisplayUnits::Kind::Delta) >= 0 ? "+" : "").arg(DisplayUnits::value(slope * 10, unit, DisplayUnits::Kind::Delta), 0, 'f', 2));
        }
        p.setPen(palette().text().color());
        for (int y = (first / 10 + 1) * 10; y <= years.back().year; y += 10) {
            const double x = r.left() + (y - first) * barW + barW / 2;
            p.drawLine(QPointF{x, r.bottom()}, QPointF{x, r.bottom() + 4});
            p.drawText(QRectF{x - 24, r.bottom() + 5, 48, 16}, Qt::AlignCenter, QString::number(y));
        }
    }
    void mouseMoveEvent(QMouseEvent * e) override {
        const auto r = plot();
        if (years.empty() || !r.contains(e->position())) {
            QToolTip::hideText();
            return;
        }
        const size_t i = std::min(years.size() - 1, static_cast<size_t>((e->position().x() - r.left()) / (r.width() / years.size())));
        const auto& y = years[i];
        if (std::isnan(y.value)) {
            return;
        }
        QString text = QString{"%1: %2 %3"}.arg(y.year).arg(DisplayUnits::value(y.value, unit), 0, 'f', 1).arg(QString::fromStdString(DisplayUnits::label(unit)));
        if (!std::isnan(climate)) {
            const double d = DisplayUnits::value(y.value - climate, unit, DisplayUnits::Kind::Delta);
            text += QString{"  (%1%2 from the 1991-2020 average)"}.arg(d >= 0 ? "+" : "").arg(d, 0, 'f', 1);
        }
        QToolTip::showText(e->globalPosition().toPoint(), text, this);
    }
};

TempHistoryViewer::TempHistoryViewer(Window * parent, double lat, double lon, const QDate& upTo, bool station) : Window{parent} {
    setAttribute(Qt::WA_DeleteOnClose);
    setTitle("Temperature history at a place (ERA5)");
    auto * page = new QWidget{this};
    auto * column = new QVBoxLayout{page};
    auto * row = new QHBoxLayout;
    savedBox = UiStandards::combo(page);
    savedBox->addItem("Saved locations...", QVariant{});
    {
        const auto places = Location::getListLatLons();
        const auto names = Location::listOfNames();
        for (size_t i = 0; i < places.size(); i++) {
            savedBox->addItem(QString::fromStdString(i < names.size() ? names[i] : std::string{"Location"}), QPointF{places[i].lat(), places[i].lon()});
        }
    }
    latBox = new QDoubleSpinBox{page};
    lonBox = new QDoubleSpinBox{page};
    latBox->setRange(-90, 90);
    lonBox->setRange(-180, 180);
    latBox->setDecimals(2);
    lonBox->setDecimals(2);
    latBox->setValue(lat);
    lonBox->setValue(lon > 180 ? lon - 360 : lon);
    latBox->setPrefix("lat ");
    lonBox->setPrefix("lon ");
    sourceBox = UiStandards::combo(page);
    sourceBox->addItems({"ERA5 reanalysis (anywhere)", "Weather station (US, NOAA ACIS)"});
    sourceBox->setToolTip("ERA5: the reanalysis' grid point (0.25 degree), 1940 on, any place. Station: a thermometer of the U.S. cooperative network (NOAA's Regional Climate Centers), as far back as the station goes, sometimes the 1800s");
    stationBox = UiStandards::combo(page);
    stationBox->setVisible(false);
    stationBox->setMinimumWidth(300);
    periodBox = UiStandards::combo(page);
    periodBox->addItems({"Week (7 days up to the date)", "Month (to the date)", "Year (to the date)"});
    metricBox = UiStandards::combo(page);
    metricBox->addItems({"Average temperature", "Average high", "Average low", "Total precipitation"});
    dateEdit = new QDateEdit{page};
    dateEdit->setCalendarPopup(true);
    dateEdit->setDisplayFormat("yyyy-MM-dd");
    dateEdit->setDateRange(QDate{1940, 1, 1}, QDate::currentDate().addDays(-6));
    dateEdit->setDate(upTo.isValid() ? std::min(upTo, QDate::currentDate().addDays(-6)) : QDate::currentDate().addDays(-6));
    reloadButton = UiStandards::button(page, "Load");
    csvButton = UiStandards::button(page, "Save table...");
    pictureButton = UiStandards::button(page, "Save chart...");
    for (QWidget * w : std::vector<QWidget *>{savedBox, latBox, lonBox, sourceBox, stationBox, periodBox, metricBox, dateEdit, reloadButton, csvButton, pictureButton}) {
        row->addWidget(w);
    }
    row->addStretch();
    column->addLayout(row);
    status = new QLabel{page};
    status->setWordWrap(true);
    column->addWidget(status);
    chart = new TempHistoryChart{page};
    column->addWidget(chart, 1);
    summary = new QLabel{page};
    summary->setWordWrap(true);
    summary->setTextInteractionFlags(Qt::TextSelectableByMouse);
    column->addWidget(summary);
    setCentralWidget(page);
    setSize(1100, 760);
    QObject::connect(reloadButton, &QPushButton::clicked, this, [this] { load(); });
    QObject::connect(csvButton, &QPushButton::clicked, this, [this] { saveCsv(); });
    QObject::connect(pictureButton, &QPushButton::clicked, this, [this] { savePicture(); });
    ChartExport::install(chart, "Temperature history");
    QObject::connect(savedBox, &QComboBox::activated, this, [this] (int i) {
        const auto point = savedBox->itemData(i).toPointF();
        if (i > 0) {
            latBox->setValue(point.x());
            lonBox->setValue(point.y());
            load();
        }
    });
    QObject::connect(sourceBox, &QComboBox::currentIndexChanged, this, [this] {
        stationBox->setVisible(sourceBox->currentIndex() == 1);
        load();
    });
    QObject::connect(stationBox, &QComboBox::activated, this, [this] (int i) {
        if (i >= 0) {
            loadStation(stationBox->itemData(i).toString(), stationBox->itemText(i));
        }
    });
    for (auto * box : {periodBox, metricBox}) {
        QObject::connect(box, &QComboBox::currentIndexChanged, this, [this] { recompute(); });
    }
    QObject::connect(dateEdit, &QDateEdit::dateChanged, this, [this] { recompute(); });
    if (station) {
        sourceBox->blockSignals(true);
        sourceBox->setCurrentIndex(1);
        sourceBox->blockSignals(false);
        stationBox->setVisible(true);
    }
    QWidget::show();
    load();
}

void TempHistoryViewer::load() {
    sourceBox->currentIndex() == 1 ? loadStations() : loadEra();
}

// the daily record is in: held, drawn
void TempHistoryViewer::takeDays(std::vector<Day> list, const QString& note) {
    days = std::move(list);
    recompute();
    status->setText(note);
}

namespace {
    using Day = TempHistoryViewer::Day;
    constexpr qint16 noValue = -32768;
    constexpr quint32 historyMagic = 0x57584831;   // "WXH1"

    qint16 tenths(double v) { return std::isnan(v) ? noValue : static_cast<qint16>(std::lround(v * 10.0)); }
    double fromTenths(qint16 v) { return v == noValue ? std::nan("") : v / 10.0; }

    // the days, kept as whole tenths of a degree (or of a mm) in 16 bits, deflated by the permanent cache: the record since 1940 is about 150 KB
    void saveHistory(const PermanentCache& store, const std::string& name, const std::vector<Day>& days, double lat, double lon) {
        if (days.empty()) {
            return;
        }
        QByteArray raw;
        {
            QDataStream out{&raw, QIODevice::WriteOnly};
            out.setByteOrder(QDataStream::LittleEndian);
            out << historyMagic << lat << lon << static_cast<qint32>(days.front().date.toJulianDay()) << static_cast<qint32>(days.size());
            for (const auto& pick : {0, 1, 2, 3}) {
                for (const auto& d : days) {
                    out << tenths(pick == 0 ? d.mean : pick == 1 ? d.high : pick == 2 ? d.low : d.precip);
                }
            }
        }
        store.write(name, raw.toStdString());
    }

    bool loadHistory(const PermanentCache& store, const std::string& name, std::vector<Day>& days, double& lat, double& lon) {
        const auto raw = QByteArray::fromStdString(store.read(name));
        QDataStream in{raw};
        in.setByteOrder(QDataStream::LittleEndian);
        quint32 magic = 0;
        qint32 first = 0, count = 0;
        in >> magic >> lat >> lon >> first >> count;
        if (in.status() != QDataStream::Ok || magic != historyMagic || count <= 0 || count > 200000 || raw.size() < 28 + count * 8) {
            return false;
        }
        std::vector<qint16> values(static_cast<size_t>(count) * 4);
        for (auto& v : values) {
            in >> v;
        }
        for (int i = 0; i < count; i++) {
            const auto n = static_cast<size_t>(count);
            days.push_back({QDate::fromJulianDay(first + i), fromTenths(values[i]), fromTenths(values[n + i]), fromTenths(values[2 * n + i]), fromTenths(values[3 * n + i])});
        }
        return true;
    }

    // the service's answer for the days from..to at the place; one try again a minute later when it says its minute is used
    bool readEra(double lat, double lon, const QDate& from, const QDate& to, std::vector<Day>& out, double& snappedLat, double& snappedLon, QString& note) {
        const auto url = "https://archive-api.open-meteo.com/v1/archive?latitude=" + std::to_string(lat) + "&longitude=" + std::to_string(lon) + "&start_date=" + from.toString("yyyy-MM-dd").toStdString() +
                         "&end_date=" + to.toString("yyyy-MM-dd").toStdString() + "&daily=temperature_2m_mean,temperature_2m_max,temperature_2m_min,precipitation_sum&timezone=UTC&models=era5";
        QJsonDocument doc;
        for (int attempt = 0; attempt < 2; attempt++) {
            doc = QJsonDocument::fromJson(QByteArray::fromStdString(UtilityIO::getHtml(url)));
            if (attempt == 0 && doc.object().value("reason").toString().contains("Minutely")) {
                std::this_thread::sleep_for(std::chrono::seconds{62});
                continue;
            }
            break;
        }
        const auto daily = doc.object().value("daily").toObject();
        const auto times = daily.value("time").toArray();
        if (times.isEmpty()) {
            note = doc.object().value("reason").toString("no answer from the archive service");
            return false;
        }
        const auto mean = daily.value("temperature_2m_mean").toArray(), high = daily.value("temperature_2m_max").toArray(), low = daily.value("temperature_2m_min").toArray(), rain = daily.value("precipitation_sum").toArray();
        const auto number = [] (const QJsonValue& v) { return v.isNull() ? std::nan("") : v.toDouble(std::nan("")); };
        for (int i = 0; i < times.size(); i++) {
            out.push_back({QDate::fromString(times[i].toString(), "yyyy-MM-dd"), number(mean[i]), number(high[i]), number(low[i]), number(rain[i])});
        }
        snappedLat = doc.object().value("latitude").toDouble(lat);
        snappedLon = doc.object().value("longitude").toDouble(lon);
        return true;
    }
}

// the whole record of daily temperatures at the place, in one request
void TempHistoryViewer::loadEra() {
    const int mine = ++generation;
    const double lat = latBox->value(), lon = lonBox->value();
    status->setText("Reading the ERA5 daily temperatures since 1940 for " + QString::number(lat, 'f', 2) + ", " + QString::number(lon, 'f', 2) + " ...");
    auto result = std::make_shared<std::vector<Day>>();
    auto note = std::make_shared<QString>();
    auto where = std::make_shared<std::pair<double, double>>(lat, lon);
    new FutureVoid{this, [=, this] {
        // kept for good in the data folder, a file for each grid point (0.25 degrees: the places Open-Meteo snaps to the same point share it), so that a visit asks the service only for the newest weeks
        // (a request for the whole record weighs about 2,300 calls of the 10,000 a day, one for a month 1)
        const PermanentCache store{"temperature-history"};
        const auto name = "era5_" + QString::number(std::round(lat * 4) / 4, 'f', 2).toStdString() + "_" + QString::number(std::round(lon * 4) / 4, 'f', 2).toStdString();
        std::vector<Day> kept;
        double keptLat = lat, keptLon = lon;
        if (!loadHistory(store, name, kept, keptLat, keptLon)) {
            kept.clear();
        }
        const QDate last = QDate::currentDate().addDays(-6);
        QDate from{1940, 1, 1};
        if (!kept.empty()) {
            from = std::max(from, kept.back().date.addDays(-30));   // the newest days of ERA5 are revised: the last month is asked again
        }
        std::vector<Day> got;
        if (from <= last) {
            std::vector<Day> fresh;
            if (readEra(lat, lon, from, last, fresh, keptLat, keptLon, *note)) {
                got = std::move(fresh);
            } else if (kept.empty()) {
                return;   // note says why
            }
        }
        if (!got.empty()) {
            while (!kept.empty() && kept.back().date >= got.front().date) {
                kept.pop_back();
            }
            kept.insert(kept.end(), got.begin(), got.end());
            saveHistory(store, name, kept, keptLat, keptLon);
        }
        *result = std::move(kept);
        where->first = keptLat;
        where->second = keptLon;
    }, [=, this] {
        if (closed || mine != generation) {
            return;
        }
        if (result->empty()) {
            status->setText("No temperatures: " + *note);
            return;
        }
        usedLat = where->first;
        usedLon = where->second;
        takeDays(std::move(*result), QString{"ERA5 reanalysis (ECMWF / Copernicus Climate Change Service, 0.25 degree), through Open-Meteo.com, for the grid point at %1, %2 (the place asked for snaps to it). Days are UTC days."}.arg(usedLat, 0, 'f', 2).arg(usedLon, 0, 'f', 2));
    }};
}

namespace {
    double kilometers(double lat1, double lon1, double lat2, double lon2) {
        const double r = 3.14159265358979 / 180.0;
        const double a = std::sin((lat2 - lat1) * r / 2), b = std::sin((lon2 - lon1) * r / 2);
        return 12742.0 * std::asin(std::sqrt(a * a + std::cos(lat1 * r) * std::cos(lat2 * r) * b * b));
    }
    struct Station {
        QString name, id, range;
        double km{0};
        int firstYear{9999}, lastYear{0};
    };
    std::string acis(const char * service, const QJsonObject& params) {
        return UtilityIO::getHtml(std::string{"https://data.rcc-acis.org/"} + service + "?params=" + QUrl::toPercentEncoding(QString::fromUtf8(QJsonDocument{params}.toJson(QJsonDocument::Compact))).toStdString());
    }
}

// the stations round the place that have temperatures (the long records and the near ones first), then the record of the best
void TempHistoryViewer::loadStations() {
    const int mine = ++generation;
    const double lat = latBox->value(), lon = lonBox->value();
    status->setText("Looking for weather stations near " + QString::number(lat, 'f', 2) + ", " + QString::number(lon, 'f', 2) + " ...");
    auto found = std::make_shared<std::vector<Station>>();
    new FutureVoid{this, [=, this] {
        const double dLat = 0.9, dLon = 0.9 / std::max(0.3, std::cos(lat * 3.14159265358979 / 180.0));
        QJsonObject params;
        params["bbox"] = QString{"%1,%2,%3,%4"}.arg(lon - dLon).arg(lat - dLat).arg(lon + dLon).arg(lat + dLat);
        params["meta"] = "name,ll,sids,valid_daterange,state";
        params["elems"] = "avgt,maxt,mint";
        const auto doc = QJsonDocument::fromJson(QByteArray::fromStdString(acis("StnMeta", params)));
        for (const auto& item : doc.object().value("meta").toArray()) {
            const auto o = item.toObject();
            const auto ll = o.value("ll").toArray();
            const auto ranges = o.value("valid_daterange").toArray();
            const auto sids = o.value("sids").toArray();
            if (ll.size() < 2 || ranges.isEmpty() || sids.isEmpty()) {
                continue;
            }
            Station s;
            s.name = o.value("name").toString() + ", " + o.value("state").toString();
            s.id = sids[0].toString().section(' ', 0, 0);
            s.km = kilometers(lat, lon, ll[1].toDouble(), ll[0].toDouble());
            for (const auto& r : ranges) {   // the temperature elements: the longest of their records
                const auto pair = r.toArray();
                if (pair.size() == 2 && !pair[0].toString().isEmpty()) {
                    s.firstYear = std::min(s.firstYear, pair[0].toString().left(4).toInt());
                    s.lastYear = std::max(s.lastYear, pair[1].toString().left(4).toInt());
                }
            }
            if (s.firstYear < 9999) {
                s.range = QString{"%1-%2"}.arg(s.firstYear).arg(s.lastYear);
                found->push_back(s);
            }
        }
        // those still reporting first; then by the length of the record against the distance: a record of 100 years 40 km off is a better thermometer than a new one at the door
        const int now = QDate::currentDate().year();
        std::sort(found->begin(), found->end(), [now] (const Station& a, const Station& b) {
            const bool aLive = a.lastYear >= now - 1, bLive = b.lastYear >= now - 1;
            if (aLive != bLive) {
                return aLive;
            }
            const double aScore = (now - a.firstYear) - a.km * 0.7, bScore = (now - b.firstYear) - b.km * 0.7;
            return aScore > bScore;
        });
    }, [=, this] {
        if (closed || mine != generation) {
            return;
        }
        stationBox->clear();
        for (const auto& s : *found) {
            stationBox->addItem(QString{"%1  (%2 km, %3)"}.arg(s.name).arg(s.km, 0, 'f', 0).arg(s.range), s.id);
        }
        if (found->empty()) {
            status->setText("No weather station with temperatures within about 100 km (the stations are the United States'; try ERA5).");
            return;
        }
        loadStation(found->front().id, stationBox->itemText(0));
    }};
}

void TempHistoryViewer::loadStation(const QString& id, const QString& name) {
    const int mine = ++generation;
    status->setText("Reading the daily temperatures of " + name + " ...");
    auto result = std::make_shared<std::vector<Day>>();
    new FutureVoid{this, [=, this] {
        QJsonObject params;
        params["sid"] = id;
        params["sdate"] = "por";
        params["edate"] = "por";
        QJsonArray elems;
        for (const char * e : {"avgt", "maxt", "mint", "pcpn"}) {
            QJsonObject o;
            o["name"] = e;
            elems.append(o);
        }
        params["elems"] = elems;
        const auto doc = QJsonDocument::fromJson(QByteArray::fromStdString(acis("StnData", params)));
        const auto number = [] (const QJsonValue& v) {   // degrees F as text; "M" missing, "T" trace
            bool ok = false;
            const double f = v.toString().toDouble(&ok);
            return ok ? (f - 32.0) / 1.8 : std::nan("");
        };
        for (const auto& row : doc.object().value("data").toArray()) {
            const auto r = row.toArray();
            if (r.size() >= 5) {
                const auto text = r[4].toString();   // inches; "T" a trace; "M" missing; "S" a total kept for the days after it
                double rain = std::nan("");
                bool ok = false;
                if (text == "T") {
                    rain = 0.0;
                } else if (const double inches = text.toDouble(&ok); ok) {
                    rain = inches * 25.4;
                }
                result->push_back({QDate::fromString(r[0].toString(), "yyyy-MM-dd"), number(r[1]), number(r[2]), number(r[3]), rain});
            }
        }
    }, [=, this] {
        if (closed || mine != generation) {
            return;
        }
        if (result->empty()) {
            status->setText("No temperatures came for " + name + ".");
            return;
        }
        usedLat = latBox->value();
        usedLon = lonBox->value();
        takeDays(std::move(*result), "Weather station " + name + ": the daily temperatures and precipitation of the U.S. cooperative network (NOAA's Regional Climate Centers, ACIS), as far back as the station has them. Days are the observers' own (usually ending in the morning or at midnight).");
    }};
}

void TempHistoryViewer::recompute() {
    if (days.empty()) {
        return;
    }
    const int mode = periodBox->currentIndex(), metric = metricBox->currentIndex();
    const bool rain = metric == 3;
    const QDate end = dateEdit->date();
    std::vector<YearValue> years;
    for (int y = days.front().date.year(); y <= days.back().date.year(); y++) {
        const int month = end.month();
        const int day = (month == 2 && end.day() == 29 && !QDate::isLeapYear(y)) ? 28 : end.day();
        const QDate stop{y, month, std::min(day, QDate{y, month, 1}.daysInMonth())};
        const QDate start = mode == 0 ? stop.addDays(-6) : mode == 1 ? QDate{y, month, 1} : QDate{y, 1, 1};
        const int expected = static_cast<int>(start.daysTo(stop)) + 1;
        double sum = 0;
        int n = 0;
        const auto from = std::lower_bound(days.begin(), days.end(), start, [] (const Day& d, const QDate& v) { return d.date < v; });
        for (auto it = from; it != days.end() && it->date <= stop; ++it) {
            const double v = metric == 0 ? it->mean : metric == 1 ? it->high : metric == 2 ? it->low : it->precip;
            if (!std::isnan(v)) {
                sum += v;
                n++;
            }
        }
        YearValue value;
        value.year = y;
        value.count = n;
        // a total needs nearly every day (a missing day is rain that is not counted); an average takes what there is
        if (n > 0 && n >= expected * (rain ? 0.95 : 0.7)) {
            value.value = rain ? sum : sum / n;
        }
        years.push_back(value);
    }
    const std::string unitName = rain ? "mm" : "deg C";
    // the 1991-2020 average and the rank of the year asked for
    double climateSum = 0;
    int climateN = 0;
    for (const auto& y : years) {
        if (y.year >= 1991 && y.year <= 2020 && !std::isnan(y.value)) {
            climateSum += y.value;
            climateN++;
        }
    }
    const double climate = climateN > 0 ? climateSum / climateN : std::nan("");
    const int year = end.year();
    const YearValue * now = nullptr;
    for (const auto& y : years) {
        if (y.year == year) {
            now = &y;
        }
    }
    static const char * const periodNames[] = {"the 7 days up to", "the days of the month up to", "the days of the year up to"};
    static const char * const metricNames[] = {"average temperature", "average high", "average low", "total precipitation"};
    const QString dayText = end.toString("MMM d");
    const QString title = QString{"%1, %2 %3 (every year %4-%5)"}.arg(metricNames[metric]).arg(periodNames[mode]).arg(dayText).arg(years.front().year).arg(years.back().year);
    chart->setData(years, year, climate, title.left(1).toUpper() + title.mid(1), unitName, rain);
    shownYears.clear();
    for (const auto& y : years) {
        if (!std::isnan(y.value)) {
            shownYears.emplace_back(y.year, y.value);
        }
    }
    csvTitle = title;
    csvUnit = unitName;
    csvClimate = climate;
    const auto unit = QString::fromStdString(DisplayUnits::label(unitName));
    const auto show = [&] (double c) { return QString::number(DisplayUnits::value(c, unitName), 'f', rain ? 2 : 1) + " " + unit; };
    const auto delta = [&] (double c) { const double d = DisplayUnits::value(c, unitName, DisplayUnits::Kind::Delta); return QString{"%1%2 %3"}.arg(d >= 0 ? "+" : "").arg(d, 0, 'f', rain ? 2 : 1).arg(unit); };
    std::vector<const YearValue *> ranked;
    for (const auto& y : years) {
        if (!std::isnan(y.value)) {
            ranked.push_back(&y);
        }
    }
    std::sort(ranked.begin(), ranked.end(), [] (const YearValue * a, const YearValue * b) { return a->value > b->value; });
    const char * top = rain ? "wettest" : "warmest", * bottom = rain ? "driest" : "coldest";
    QString text;
    if (now != nullptr && !std::isnan(now->value)) {
        const auto position = std::find(ranked.begin(), ranked.end(), now);
        const int rank = static_cast<int>(position - ranked.begin()) + 1;
        text = QString{"%1: %2"}.arg(year).arg(show(now->value));
        if (!std::isnan(climate)) {
            text += QString{", %1 from the 1991-2020 average of %2"}.arg(delta(now->value - climate)).arg(show(climate));
            if (rain && climate > 0) {
                text += QString{" (%1% of it)"}.arg(now->value / climate * 100.0, 0, 'f', 0);
            }
        }
        text += QString{". The %1 %2 of the %3 years (and the %4 %5)."}.arg(rank).arg(top).arg(ranked.size()).arg(static_cast<int>(ranked.size()) - rank + 1).arg(bottom);
    } else {
        text = QString{"%1: not enough days (the record has gaps, or ends before the date: another station may have it)."}.arg(year);
    }
    const auto list = [&] (bool first) {
        QStringList parts;
        for (int i = 0; i < 5 && i < static_cast<int>(ranked.size()); i++) {
            const auto * y = first ? ranked[static_cast<size_t>(i)] : ranked[ranked.size() - 1 - static_cast<size_t>(i)];
            parts << QString{"%1 (%2)"}.arg(y->year).arg(show(y->value));
        }
        return parts.join(",  ");
    };
    text += QString{"\n%1: "}.arg(QString{top}.left(1).toUpper() + QString{top}.mid(1)) + list(true) + QString{"\n%1: "}.arg(QString{bottom}.left(1).toUpper() + QString{bottom}.mid(1)) + list(false);
    summary->setText(text);
}

// the years of the chart as a table: year, the value, the departure from the 1991-2020 average, the rank (1 the highest), the days it is made of
void TempHistoryViewer::saveCsv() {
    if (shownYears.empty()) {
        return;
    }
    const auto path = QFileDialog::getSaveFileName(this, "Save the years as a table", ChartExport::startFolder() + "/" + ChartExport::fileName("temperature history", "csv"), "CSV table (*.csv)");
    if (path.isEmpty()) {
        return;
    }
    QFile file{path};
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        status->setText("The file could not be written: " + path);
        return;
    }
    std::vector<double> sorted;
    for (const auto& [year, value] : shownYears) {
        sorted.push_back(value);
    }
    std::sort(sorted.begin(), sorted.end(), std::greater<double>{});
    QTextStream out{&file};
    out << "# " << csvTitle << "\n# " << sourceBox->currentText() << (sourceBox->currentIndex() == 1 ? ": " + stationBox->currentText() : QString{}) << ", asked for " << latBox->value() << ", " << lonBox->value() << "\n";
    out << "# values in " << (csvUnit == "mm" ? "mm" : "degrees C") << "; the average is of 1991-2020: " << csvClimate << "\n";
    out << "year,value,departure_from_1991_2020,rank_highest_first\n";
    for (const auto& [year, value] : shownYears) {
        const int rank = static_cast<int>(std::find(sorted.begin(), sorted.end(), value) - sorted.begin()) + 1;
        out << year << "," << QString::number(value, 'f', 2) << "," << (std::isnan(csvClimate) ? QString{} : QString::number(value - csvClimate, 'f', 2)) << "," << rank << "\n";
    }
    file.close();
    ChartExport::remember(path);
    status->setText("Saved " + path);
}

void TempHistoryViewer::savePicture() {
    const auto path = QFileDialog::getSaveFileName(this, "Save the chart", ChartExport::startFolder() + "/" + ChartExport::fileName("temperature history", "png"), "PNG image (*.png);;PDF document (*.pdf)");
    if (path.isEmpty()) {
        return;
    }
    const bool ok = path.endsWith(".pdf", Qt::CaseInsensitive) ? ChartExport::savePdf(chart, csvTitle, path) : ChartExport::savePng(chart, csvTitle, path);
    status->setText(ok ? "Saved " + path : "The file could not be written: " + path);
    if (ok) {
        ChartExport::remember(path);
    }
}
