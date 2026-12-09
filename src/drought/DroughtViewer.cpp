// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#include "ui/ChartExport.h"
#include "ui/ChartPainter.h"
#include "drought/DroughtViewer.h"
#include "drought/DroughtDaily.h"
#include "climate/GridAnalysis.h"
#include "util/UtilityZip.h"
#include "drought/DroughtRain.h"
#include "drought/DroughtCrops.h"
#include "drought/DroughtOutlookHistory.h"
#include "hurricane/Coast.h"
#include "climate/UtilityAcisClimate.h"
#include <algorithm>
#include <cstring>
#include <QTimeZone>
#include <atomic>
#include <functional>
#include <cmath>
#include <QHeaderView>
#include <QDir>
#include <QFile>
#include <QPainter>
#include <QTemporaryFile>
#include <QProcess>
#include <QRegularExpression>
#include <QPainterPath>
#include <QSplitter>
#include <QTimer>
#include <QVBoxLayout>
#include "common/GlobalVariables.h"
#include <QAction>
#include <QDate>
#include <QDialog>
#include <QDialogButtonBox>
#include <QListWidget>
#include <QLabel>
#include <map>
#include <set>
#include <QFileDialog>
#include <QImage>
#include <QMessageBox>
#include "objects/FutureBytes.h"
#include "objects/FutureText.h"
#include "objects/FutureVoid.h"
#include "objects/NetManager.h"
#include "objects/URL.h"
#include "ui/ActivityLabel.h"
#include "objects/PolygonWatch.h"
#include "util/To.h"
#include "models/UtilityGrib.h"
#include "settings/UIPreferences.h"
#include "util/PermanentCache.h"
#include "util/UtilityIO.h"
#include "util/UtilityString.h"
#include "util/WfoSites.h"
#include "util/DownloadText.h"
#include "ui/UiStandards.h"

namespace {
    const QColor categoryColors[5] = {QColor{"#e8d84c"}, QColor{"#fcd37f"}, QColor{"#ffaa00"}, QColor{"#e60000"}, QColor{"#730000"}};
    const char * categoryNames[5] = {"D0 abnormally dry", "D1 moderate", "D2 severe", "D3 extreme", "D4 exceptional"};
    // the box the rasters cover: the contiguous states
    constexpr double boxWest = -125.0, boxSouth = 24.0, boxEast = -66.5, boxNorth = 50.0;

    // the cells to count in: the whole country at 0.04 degree, or a state or county's own box finely enough to follow its edge
    struct Box {
        double west{boxWest}, south{boxSouth}, east{boxEast}, north{boxNorth}, step{0.04};
    };
    Box boxFor(const std::vector<UtilityDrought::Area>& areas, bool country, double coarsest, int cells) {
        Box b;
        if (country || areas.empty()) {
            b.step = coarsest;
            return b;
        }
        b.west = b.south = 1e9;
        b.east = b.north = -1e9;
        for (const auto& a : areas) {
            b.west = std::min(b.west, a.west);
            b.east = std::max(b.east, a.east);
            b.south = std::min(b.south, a.south);
            b.north = std::max(b.north, a.north);
        }
        const double extent = std::max(b.east - b.west, b.north - b.south);
        b.step = std::clamp(extent / cells, 0.004, coarsest);
        b.west -= b.step * 3;
        b.south -= b.step * 3;
        b.east += b.step * 3;
        b.north += b.step * 3;
        return b;
    }

    // the Tuesday a week before a date (yyyymmdd)
std::string mapDateBefore(const std::string& date) {
    return QDate::fromString(QString::fromStdString(date), "yyyyMMdd").addDays(-7).toString("yyyyMMdd").toStdString();
}

// the Monitor's KMZ of a date (yyyymmdd), kept for good once had (a week's map does not change)
    bool loadMonitor(const std::string& date, UtilityDrought::Monitor& out, std::string& error) {
        const PermanentCache store{"drought"};
        const auto name = "usdm_" + date + ".kmz";
        const auto got = store.fetch(name, name, 50000, [&date] { return URL::getBytes("https://droughtmonitor.unl.edu/data/kmz/usdm_" + date + ".kmz").toStdString(); });
        if (got.text.empty()) {
            error = "the map of " + date + " is not available";
            return false;
        }
        return UtilityDrought::parseKmz(got.text, out, error);
    }

    // the Census boundary file of the states or the counties, kept for good
    std::string census(bool counties) {
        const PermanentCache store{"drought"};
        const std::string name = counties ? "cb_2023_us_county_5m.zip" : "cb_2023_us_state_5m.zip";
        return store.fetch(name, name, 100000, [&name] { return URL::getBytes("https://www2.census.gov/geo/tiger/GENZ2023/shp/" + name).toStdString(); }).text;
    }
}

namespace {
    // 1st, 2nd, 3rd, 4th ... 11th, 12th, 13th, 21st
    QString ordinal(double value) {
        const int n = static_cast<int>(std::lround(value));
        const int tens = n % 100, ones = n % 10;
        return QString::number(n) + ((tens >= 11 && tens <= 13) ? "th" : ones == 1 ? "st" : ones == 2 ? "nd" : ones == 3 ? "rd" : "th");
    }

    // One of the CPC's precipitation grids (one degree, 130.5 W to 66.5 W, 20.5 N to 52.5 N: GrADS GeoTIFFs of the USDM products), kept for good once had. Millimeters; nothing is NaN.
    UtilityDrought::Field precipField(const std::string& name, const std::string& url) {
        UtilityDrought::Field field;
        const PermanentCache store{"drought"};
        const auto got = store.fetch(name, name, 2000, [&url] { return URL::getBytes(url).toStdString(); });
        if (got.text.empty() || UtilityGrib::gdalBinDir().empty()) {
            return field;
        }
        QTemporaryFile tif{QDir::tempPath() + "/wxqt_precip_XXXXXX.tif"};
        if (!tif.open()) {
            return field;
        }
        tif.write(got.text.data(), static_cast<qint64>(got.text.size()));
        tif.flush();
        const QString raw = tif.fileName() + ".raw";
        QProcess translate;
        translate.start(QString::fromStdString(UtilityGrib::gdalBinDir()) + "/gdal_translate", {"-q", "-of", "ENVI", "-ot", "Float32", tif.fileName(), raw});
        translate.waitForFinished(60000);
        QFile data{raw}, header{raw.left(raw.size() - 4) + ".hdr"};
        const auto bytes = data.open(QIODevice::ReadOnly) ? data.readAll() : QByteArray{};
        const auto hdr = header.open(QIODevice::ReadOnly) ? QString::fromUtf8(header.readAll()) : QString{};
        QFile::remove(raw);
        QFile::remove(raw + ".aux.xml");
        QFile::remove(raw.left(raw.size() - 4) + ".hdr");
        const auto number = [&hdr] (const char * key) {
            const auto m = QRegularExpression{QString{"\\b%1\\s*=\\s*([-0-9.]+)"}.arg(key)}.match(hdr);
            return m.hasMatch() ? m.captured(1).toInt() : -1;
        };
        field.columns = number("samples");
        field.rows = number("lines");
        if (field.columns != 64 || field.rows != 32 || bytes.size() != 64 * 32 * 4) {
            return {};
        }
        field.west = -130.5;
        field.north = 52.5;
        field.step = 1.0;
        field.values.resize(64 * 32);
        std::memcpy(field.values.data(), bytes.constData(), static_cast<size_t>(bytes.size()));
        if (QRegularExpression{"byte order\\s*=\\s*1"}.match(hdr).hasMatch()) {
            for (auto& v : field.values) {
                unsigned char b[4];
                std::memcpy(b, &v, 4);
                std::swap(b[0], b[3]);
                std::swap(b[1], b[2]);
                std::memcpy(&v, b, 4);
            }
        }
        for (auto& v : field.values) {
            if (v < -1e8f || std::abs(v) > 1e6f) {
                v = std::nanf("");
            }
        }
        return field;
    }
}

namespace {
    // A chart, map or table as a picture: drawn at twice its size on white with dark text whatever the dark mode of the window, written as PNG where the user chooses
    void savePicture(QWidget * widget, const QString& name, bool toFile = false) {   // toFile: `name` is the path without .png (a dev aid: no dialog)
        const auto target = toFile ? name + ".png" : ChartExport::askSave(widget->window(), "Save the picture", name, "png", "PNG pictures (*.png)");
        if (target.isEmpty()) {
            return;
        }
        QPalette light;
        light.setColor(QPalette::Window, Qt::white);
        light.setColor(QPalette::WindowText, Qt::black);
        light.setColor(QPalette::Base, Qt::white);
        light.setColor(QPalette::AlternateBase, QColor{242, 242, 242});
        light.setColor(QPalette::Text, Qt::black);
        light.setColor(QPalette::Button, QColor{240, 240, 240});
        light.setColor(QPalette::ButtonText, Qt::black);
        light.setColor(QPalette::Mid, QColor{190, 190, 190});
        light.setColor(QPalette::Dark, QColor{150, 150, 150});
        const bool hadPalette = widget->testAttribute(Qt::WA_SetPalette);
        const QPalette before = widget->palette();
        widget->setPalette(light);
        QImage image;
        bool footerDone = false;
        if (const auto * map = dynamic_cast<DroughtMap *>(widget)) {   // a map: cropped tight to its area, in the shape of the area
            image = map->tightPicture(light, widget->property("credit").toString());
            footerDone = true;
        } else {
            image = QImage{widget->size() * 2, QImage::Format_ARGB32};
            image.fill(Qt::white);
            QPainter painter{&image};
            painter.scale(2.0, 2.0);
            widget->render(&painter);
        }
        widget->setPalette(hadPalette ? before : QPalette{});
        const auto credit = widget->property("credit").toString();   // the sources, written under the picture when the widget has them (the crops tab)
        if (!credit.isEmpty() && !footerDone) {
            auto font = widget->font();
            font.setPointSizeF(font.pointSizeF() * 0.85);
            const QFontMetrics metrics{font};
            const int pictureWidth = image.width() / 2, pictureHeight = image.height() / 2;
            const int width = pictureWidth - 12;
            const int footer = metrics.boundingRect(QRect{0, 0, width, 10000}, Qt::TextWordWrap, credit).height() + 10;
            QImage taller{image.width(), image.height() + footer * 2, QImage::Format_ARGB32};
            taller.fill(Qt::white);
            {
                QPainter painter{&taller};
                painter.drawImage(0, 0, image);
                painter.scale(2.0, 2.0);
                painter.setFont(font);
                painter.setPen(QColor{80, 80, 80});
                painter.drawText(QRect{6, pictureHeight + 4, width, footer}, Qt::TextWordWrap, credit);
            }
            image = taller;
        }
        if (!image.save(target, "PNG")) {
            QMessageBox::warning(widget->window(), "Save the picture", "The picture could not be written to " + target);
        }
    }

    // the notice NASS asks of every program that uses its API (quickstats.nass.usda.gov/api, the terms of service)
    QString nassNotice() {
        return "This product uses the NASS API but is not endorsed or certified by NASS.";
    }

    // the sources written under a saved picture (savePicture reads the widget's `credit` property)
    QString monitorCredit() {
        return "Source: U.S. Drought Monitor (National Drought Mitigation Center at the University of Nebraska-Lincoln, USDA and NOAA), droughtmonitor.unl.edu";
    }
    QString normalsCredit() {
        return "Sources: NOAA Climate Prediction Center precipitation and temperature products; NOAA MRMS multi-sensor rain; NCEI ACIS station data and normals.";
    }
    QString historyCredit() {
        return "Sources: NOAA Climate Prediction Center monthly analyses and ranks; U.S. Drought Monitor statistics (National Drought Mitigation Center).";
    }
    QString dailyCredit() {
        return "Source: NOAA NCEI nClimGrid-Daily area averages; the normal of each day is the mean of that day over 1991-2020.";
    }
    QString cpcCredit() {
        return "Source: NOAA Climate Prediction Center.";
    }

    // right-click on a chart or map: save it as a picture
    void offerPicture(QWidget * widget, const QString& name) {
        widget->setContextMenuPolicy(Qt::ActionsContextMenu);
        auto * action = new QAction{"Save as a picture...", widget};
        QObject::connect(action, &QAction::triggered, widget, [widget, name] { savePicture(widget, name); });
        widget->addAction(action);
    }
}

PrecipBars::PrecipBars(QWidget * parent) : QWidget{parent} {
    setMinimumHeight(220);
    offerPicture(this, "drought_rain");
    setProperty("credit", normalsCredit());
}

void PrecipBars::setMonths(const std::vector<Month>& m, const QString& t, bool in, bool temp) {
    months = m;
    title = t;
    inches = in;
    temperature = temp;
    update();
}

void PrecipBars::paintEvent(QPaintEvent *) {
    ChartPainter p{this};
    p.setRenderHint(QPainter::Antialiasing);
    p.fillRect(rect(), palette().window());
    auto font = p.font();
    font.setPointSizeF(font.pointSizeF() * 0.9);
    p.setFont(font);
    const auto fm = p.fontMetrics();
    const double line = fm.height();
    p.setPen(palette().color(QPalette::WindowText));
    const double titleHeight = line + 6.0;
    p.drawText(QRectF{6, 2, width() - 12.0, line + 2}, Qt::AlignLeft | Qt::AlignVCenter, fm.elidedText(title, Qt::ElideRight, width() - 12));
    if (months.empty()) {
        p.drawText(rect(), Qt::AlignCenter, "Loading the months...");
        return;
    }
    const double unit = temperature ? (inches ? 1.8 : 1.0) : (inches ? 1.0 / 25.4 : 1.0);   // degrees: C or the same difference in F
    // the scale follows the data (a symmetric axis wastes half the chart when the months all lean one way); it always holds zero
    double lo = 0.0, hi = 0.0;
    for (const auto& m : months) {
        if (m.ok) {
            lo = std::min(lo, m.anomaly * unit);
            hi = std::max(hi, m.anomaly * unit);
        }
    }
    if (hi - lo < 1e-9) {
        hi = 1.0;
    }
    const int decimals = inches ? 1 : 0;
    // a value label sits beyond the end of its bar: leave room for it
    const double room = line + 4.0;
    const QRectF plot{fm.horizontalAdvance("-00.0") + 12.0, titleHeight + room, width() - fm.horizontalAdvance("-00.0") - 20.0, height() - titleHeight - room * 2.0 - line - 8.0};
    if (plot.height() < 20 || plot.width() < 20) {
        return;
    }
    const double span = hi - lo;
    const double scale = plot.height() / span;
    const auto y = [&] (double v) { return plot.bottom() - (v - lo) * scale; };
    // gridlines at round numbers
    const double raw = span / 4.0, mag = std::pow(10.0, std::floor(std::log10(raw)));
    const double step = mag * (raw / mag > 5 ? 10 : raw / mag > 2 ? 5 : raw / mag > 1 ? 2 : 1);
    for (double v = std::ceil(lo / step - 1e-9) * step; v <= hi + 1e-9; v += step) {
        const bool zeroLine = std::abs(v) < step * 1e-6;
        p.setPen(zeroLine ? QColor{128, 128, 128, 200} : QColor{128, 128, 128, 70});
        p.drawLine(QPointF{plot.left(), y(v)}, QPointF{plot.right(), y(v)});
        p.setPen(palette().color(QPalette::WindowText));
        p.drawText(QRectF{0, y(v) - line / 2, plot.left() - 4, line}, Qt::AlignRight | Qt::AlignVCenter, QString::number(zeroLine ? 0.0 : v, 'f', step < 1 ? 1 : decimals));
    }
    const double zero = y(0.0);
    const double slot = plot.width() / static_cast<double>(months.size());
    for (size_t i = 0; i < months.size(); i++) {
        const auto& m = months[i];
        const double x = plot.left() + slot * static_cast<double>(i);
        p.setPen(palette().color(QPalette::WindowText));
        p.drawText(QRectF{x, plot.bottom() + room + 2, slot, line}, Qt::AlignHCenter | Qt::AlignTop, fm.elidedText(m.label, Qt::ElideRight, static_cast<int>(slot)));
        if (!m.ok) {
            continue;
        }
        const double value = m.anomaly * unit;
        const QRectF bar{x + slot * 0.18, value >= 0 ? y(value) : zero, slot * 0.64, std::abs(value) * scale};
        p.setPen(Qt::NoPen);
        const QColor up = temperature ? QColor{"#c0392b"} : QColor{"#3b8f5a"}, down = temperature ? QColor{"#2b6cb0"} : QColor{"#b5793a"};
        p.setBrush(value >= 0 ? up : down);
        if (m.partial) {
            p.setBrush(QBrush{value >= 0 ? up : down, Qt::BDiagPattern});
            p.setPen(value >= 0 ? up : down);
        }
        p.drawRect(bar);
        p.setPen(palette().color(QPalette::WindowText));
        p.drawText(QRectF{x, value >= 0 ? bar.top() - line - 1 : bar.bottom() + 1, slot, line}, Qt::AlignHCenter | Qt::AlignVCenter, QString{"%1%2"}.arg(value > 0 ? "+" : "").arg(value, 0, 'f', decimals));
    }
}

HistoryChart::HistoryChart(QWidget * parent) : QWidget{parent} {
    setMinimumHeight(300);
    offerPicture(this, "drought_history");
    setProperty("credit", historyCredit());
}

void HistoryChart::setSeries(const std::vector<Point>& p, const QString& t, const QString& u, bool b, double ref, bool warm, double lo, double hi) {
    points = p;
    title = t;
    unit = u;
    bars = b;
    reference = ref;
    warmIsRed = warm;
    low = lo;
    high = hi;
    update();
}

DailyChart::DailyChart(QWidget * parent)
    : QWidget{parent}
{
    setMinimumHeight(260);
}

void DailyChart::setDays(const std::vector<Day>& newDays, const QString& newTitle, const QString& newUnit) {
    days = newDays;
    title = newTitle;
    unit = newUnit;
    update();
}

void DailyChart::setMessage(const QString& text) {
    message = text;
    days.clear();
    update();
}

void DailyChart::paintEvent(QPaintEvent *) {
    ChartPainter p{this};
    p.setRenderHint(QPainter::Antialiasing);
    p.fillRect(rect(), palette().window());
    p.setPen(palette().color(QPalette::WindowText));
    p.drawText(QRectF{6, 2, width() - 12.0, 20}, Qt::AlignLeft | Qt::AlignVCenter, p.fontMetrics().elidedText(title, Qt::ElideRight, width() - 12));
    const QRectF plot{56.0, 28.0, width() - 70.0, height() - 62.0};
    if (days.size() < 2) {
        p.drawText(plot, Qt::AlignCenter | Qt::TextWordWrap, message);
        return;
    }
    double lo = 0.0, hi = 0.0;
    for (const auto& d : days) {
        lo = std::min(lo, d.value);
        hi = std::max(hi, d.value);
    }
    if (hi - lo < 1e-9) {
        hi = lo + 1.0;
    }
    const double pad = (hi - lo) * 0.06;
    lo -= pad;
    hi += pad;
    const auto y = [&] (double v) { return plot.bottom() - (v - lo) / (hi - lo) * plot.height(); };
    const double span = static_cast<double>(days.front().date.daysTo(days.back().date));
    const auto x = [&] (const QDate& date) { return plot.left() + plot.width() * (span > 0 ? static_cast<double>(days.front().date.daysTo(date)) / span : 0.0); };
    const double raw = (hi - lo) / 5.0, mag = std::pow(10.0, std::floor(std::log10(raw))), norm = raw / mag;
    const double step = mag * (norm > 5 ? 10 : norm > 2 ? 5 : norm > 1 ? 2 : 1);
    for (double v = std::ceil(lo / step) * step; v <= hi + 1e-9; v += step) {
        p.setPen(QColor{128, 128, 128, 90});
        p.drawLine(QPointF{plot.left(), y(v)}, QPointF{plot.right(), y(v)});
        p.setPen(palette().color(QPalette::WindowText));
        p.drawText(QRectF{0, y(v) - 8, plot.left() - 4, 16}, Qt::AlignRight | Qt::AlignVCenter, QString::number(v, 'f', step < 1 ? 1 : 0));
    }
    p.drawText(QRectF{0, plot.bottom() + 20, 80, 14}, Qt::AlignLeft, unit);
    // the months along the bottom
    for (const auto& d : days) {
        if (d.date.day() == 1) {
            p.setPen(QColor{128, 128, 128, 70});
            p.drawLine(QPointF{x(d.date), plot.top()}, QPointF{x(d.date), plot.bottom()});
            p.setPen(palette().color(QPalette::WindowText));
            p.drawText(QRectF{x(d.date) - 30, plot.bottom() + 4, 60, 14}, Qt::AlignHCenter, QLocale{QLocale::English}.monthName(d.date.month(), QLocale::ShortFormat) + (d.date.month() == 1 ? " " + QString::number(d.date.year()) : QString{}));
        }
    }
    // the filled area: the part above zero red, the part below blue (each piece cut at zero)
    const double zero = y(0.0);
    const auto fill = [&] (bool above) {
        QPolygonF poly;
        for (size_t i = 0; i < days.size(); i++) {
            const double v = days[i].value;
            const double px = x(days[i].date), py = y(v);
            if (i > 0) {
                const double pv = days[i - 1].value;
                if ((pv >= 0) != (v >= 0)) {   // crosses zero between the two days
                    const double t = pv / (pv - v);
                    const double cx = x(days[i - 1].date) + (px - x(days[i - 1].date)) * t;
                    poly << QPointF{cx, zero};
                }
            }
            poly << QPointF{px, above ? std::min(py, zero) : std::max(py, zero)};
        }
        QPolygonF closed = poly;
        closed << QPointF{poly.last().x(), zero} << QPointF{poly.first().x(), zero};
        p.setPen(Qt::NoPen);
        p.setBrush(above ? QColor{229, 57, 53, 170} : QColor{49, 110, 190, 170});
        p.drawPolygon(closed);
    };
    fill(true);
    fill(false);
    QPolygonF line;
    for (const auto& d : days) {
        line << QPointF{x(d.date), y(d.value)};
    }
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen{QColor{150, 30, 20}, 1.6});
    p.drawPolyline(line);
    p.setPen(QPen{palette().color(QPalette::WindowText), 1.2});
    p.drawLine(QPointF{plot.left(), zero}, QPointF{plot.right(), zero});
}

void HistoryChart::paintEvent(QPaintEvent *) {
    ChartPainter p{this};
    p.setRenderHint(QPainter::Antialiasing);
    p.fillRect(rect(), palette().window());
    p.setPen(palette().color(QPalette::WindowText));
    p.drawText(QRectF{6, 2, width() - 12.0, 20}, Qt::AlignLeft | Qt::AlignVCenter, p.fontMetrics().elidedText(title, Qt::ElideRight, width() - 12));
    const QRectF plot{56.0, 28.0, width() - 70.0, height() - 78.0};
    if (points.size() < 2) {
        p.drawText(plot, Qt::AlignCenter, "Building the history...");
        return;
    }
    double lo = low, hi = high;
    for (const auto& pt : points) {
        if (pt.ok) {
            lo = std::min(lo, pt.value);
            hi = std::max(hi, pt.value);
        }
    }
    if (hi - lo < 1e-9) {
        hi = lo + 1.0;
    }
    const double pad = (hi - lo) * 0.06;
    lo -= bars ? 0.0 : pad;
    hi += pad;
    const auto y = [&] (double v) { return plot.bottom() - (v - lo) / (hi - lo) * plot.height(); };
    const auto x = [&] (size_t i) { return plot.left() + plot.width() * (static_cast<double>(i) + 0.5) / static_cast<double>(points.size()); };
    // the scale
    const double step = std::pow(10.0, std::floor(std::log10((hi - lo) / 4.0))) * ((hi - lo) / 4.0 / std::pow(10.0, std::floor(std::log10((hi - lo) / 4.0))) > 5 ? 5 : (hi - lo) / 4.0 / std::pow(10.0, std::floor(std::log10((hi - lo) / 4.0))) > 2 ? 2 : 1);
    for (double v = std::ceil(lo / step) * step; v <= hi + 1e-9; v += step) {
        p.setPen(QColor{128, 128, 128, 90});
        p.drawLine(QPointF{plot.left(), y(v)}, QPointF{plot.right(), y(v)});
        p.setPen(palette().color(QPalette::WindowText));
        p.drawText(QRectF{0, y(v) - 8, plot.left() - 4, 16}, Qt::AlignRight | Qt::AlignVCenter, QString::number(v, 'f', step < 1 ? 1 : 0));
    }
    p.drawText(QRectF{0, plot.bottom() + 20, 60, 14}, Qt::AlignLeft, unit);
    if (!std::isnan(reference)) {
        p.setPen(QPen{QColor{90, 90, 90}, 1.2, Qt::DashLine});
        p.drawLine(QPointF{plot.left(), y(reference)}, QPointF{plot.right(), y(reference)});
    }
    // the years along the bottom
    p.setPen(palette().color(QPalette::WindowText));
    for (size_t i = 0; i < points.size(); i++) {
        if (points[i].month.endsWith("-01")) {
            p.drawText(QRectF{x(i) - 24, plot.bottom() + 4, 48, 14}, Qt::AlignHCenter, points[i].month.left(4));
            p.setPen(QColor{128, 128, 128, 70});
            p.drawLine(QPointF{x(i), plot.top()}, QPointF{x(i), plot.bottom()});
            p.setPen(palette().color(QPalette::WindowText));
        }
    }
    const double slot = plot.width() / static_cast<double>(points.size());
    if (bars) {
        const double zero = y(0.0);
        for (size_t i = 0; i < points.size(); i++) {
            if (!points[i].ok) {
                continue;
            }
            const double v = points[i].value;
            const QColor up = warmIsRed ? QColor{"#c0392b"} : QColor{"#3b8f5a"}, down = warmIsRed ? QColor{"#2b6cb0"} : QColor{"#b5793a"};
            p.setPen(Qt::NoPen);
            p.setBrush(v >= 0 ? up : down);
            p.drawRect(QRectF{x(i) - slot * 0.4, std::min(zero, y(v)), slot * 0.8, std::abs(y(v) - zero)});
        }
    } else {
        QPainterPath path;
        bool started = false;
        for (size_t i = 0; i < points.size(); i++) {
            if (!points[i].ok) {
                started = false;
                continue;
            }
            const QPointF at{x(i), y(points[i].value)};
            started ? path.lineTo(at) : path.moveTo(at);
            started = true;
        }
        p.setPen(QPen{QColor{"#2b6cb0"}, 2.0});
        p.setBrush(Qt::NoBrush);
        p.drawPath(path);
    }
}

DroughtChart::DroughtChart(QWidget * parent) : QWidget{parent} {
    setMinimumHeight(250);
    offerPicture(this, "drought_share_by_week");
    setProperty("credit", monitorCredit());
}

void DroughtChart::setWeeks(const std::vector<Week>& w, const QString& t) {
    weeks = w;
    title = t;
    update();
}

void DroughtChart::paintEvent(QPaintEvent *) {
    ChartPainter p{this};
    p.setRenderHint(QPainter::Antialiasing);
    p.fillRect(rect(), palette().window());
    p.setPen(palette().color(QPalette::WindowText));
    auto font = p.font();
    font.setPointSizeF(font.pointSizeF() * 0.9);
    p.setFont(font);
    // the key goes along the bottom, on as many lines as it needs
    int keyLines = 1;
    {
        double at = 4.0;
        for (int c = 0; c < 5; c++) {
            const double need = 18 + p.fontMetrics().horizontalAdvance(QString{"%1 %2%"}.arg(categoryNames[c]).arg(100.0, 0, 'f', 1)) + 12;
            if (at + need > width()) {
                at = 4.0;
                keyLines++;
            }
            at += need;
        }
    }
    const QRectF plot{44.0, 24.0, width() - 56.0, height() - 24.0 - 22.0 - 15.0 * keyLines - 4.0};
    p.drawText(QRectF{4, 2, width() - 8.0, 18}, Qt::AlignLeft | Qt::AlignVCenter, p.fontMetrics().elidedText(title, Qt::ElideRight, width() - 8));
    if (weeks.size() < 2) {
        p.drawText(plot, Qt::AlignCenter, "Loading the weeks...");
        return;
    }
    double top = 20.0;
    for (const auto& w : weeks) {
        top = std::max(top, w.d[0]);
    }
    top = std::min(100.0, std::ceil(top / 10.0) * 10.0);
    for (double v = 0; v <= top + 0.1; v += top > 60 ? 20 : 10) {
        const double y = plot.bottom() - v / top * plot.height();
        p.setPen(QColor{128, 128, 128, 90});
        p.drawLine(QPointF{plot.left(), y}, QPointF{plot.right(), y});
        p.setPen(palette().color(QPalette::WindowText));
        p.drawText(QRectF{0, y - 8, plot.left() - 4, 16}, Qt::AlignRight | Qt::AlignVCenter, QString::number(v, 'f', 0) + "%");
    }
    const auto x = [&] (size_t i) { return plot.left() + plot.width() * static_cast<double>(i) / static_cast<double>(weeks.size() - 1); };
    for (int c = 4; c >= 0; c--) {
        QPainterPath path;
        for (size_t i = 0; i < weeks.size(); i++) {
            const QPointF at{x(i), plot.bottom() - weeks[i].d[c] / top * plot.height()};
            i == 0 ? path.moveTo(at) : path.lineTo(at);
        }
        p.setPen(QPen{categoryColors[c].darker(c == 0 ? 130 : 100), 2.0});
        p.setBrush(Qt::NoBrush);
        p.drawPath(path);
    }
    p.setPen(palette().color(QPalette::WindowText));
    for (size_t i = 0; i < weeks.size(); i += std::max<size_t>(1, weeks.size() / 5)) {
        p.drawText(QRectF{x(i) - 30, plot.bottom() + 3, 60, 14}, Qt::AlignHCenter, weeks[i].date.toString("MMM d"));
    }
    double legendX = 4.0, legendY = height() - 6.0;
    for (int c = 0; c < 5; c++) {   // the key, with the newest week's number
        const QString text = QString{"%1 %2%"}.arg(categoryNames[c]).arg(weeks.back().d[c], 0, 'f', 1);
        const double need = 18 + p.fontMetrics().horizontalAdvance(text) + 12;
        if (legendX + need > width()) {
            legendX = 4.0;
            legendY -= 15.0;
        }
        p.setPen(QPen{categoryColors[c].darker(c == 0 ? 130 : 100), 3.0});
        p.drawLine(QPointF{legendX, legendY - 4.0}, QPointF{legendX + 14, legendY - 4.0});
        p.setPen(palette().color(QPalette::WindowText));
        p.drawText(QPointF{legendX + 18, legendY}, text);
        legendX += need;
    }
}

OutlookBars::OutlookBars(QWidget * parent) : QWidget{parent} {
    setMinimumHeight(260);
    offerPicture(this, "drought_cpc_outlook_shares");
    setProperty("credit", "Source: NOAA/NWS Climate Prediction Center, 6-10 and 8-14 day outlooks (ftp.cpc.ncep.noaa.gov/GIS/us_tempprcpfcst). Shares of the area counted by wxqt.");
}

void OutlookBars::setDays(const std::vector<Day>& d, const QString& t, bool isTemperature) {
    days = d;
    title = t;
    temperature = isTemperature;
    update();
}

namespace {
    // the bins' colors, 1 to 7 above (33 ... 90), 8 near normal, 9 to 15 below (33 ... 90); precipitation: greens for the wetter, browns for the drier
    QColor outlookColor(int bin, bool temperature) {
        static const char * const hotAbove[7] = {"#e6ad65", "#f58b44", "#e05a2b", "#c9302c", "#c42d46", "#7b2a3a", "#5a1d2a"};
        static const char * const coldBelow[7] = {"#a3c1de", "#74b0d8", "#3b9ad9", "#00539b", "#2d3e78", "#20205a", "#14144a"};
        static const char * const wet[7] = {"#b7dd9b", "#8ccf84", "#5db56a", "#2f9a5a", "#1f7a4a", "#14583a", "#0b3d2a"};
        static const char * const dry[7] = {"#e8cfa0", "#d9b06f", "#c28a45", "#a8672b", "#85481d", "#5f3114", "#401f0b"};
        if (bin == 8) {
            return QColor{"#999999"};
        }
        if (bin >= 1 && bin <= 7) {
            return QColor{temperature ? hotAbove[bin - 1] : wet[bin - 1]};
        }
        if (bin >= 9 && bin <= 15) {
            return QColor{temperature ? coldBelow[bin - 9] : dry[bin - 9]};
        }
        return QColor{Qt::lightGray};
    }
}

void OutlookBars::paintEvent(QPaintEvent *) {
    ChartPainter p{this};
    p.setRenderHint(QPainter::Antialiasing);
    p.fillRect(rect(), palette().window());
    p.setPen(palette().color(QPalette::WindowText));
    auto font = p.font();
    font.setPointSizeF(font.pointSizeF() * 0.9);
    p.setFont(font);
    const auto& order = DroughtOutlookHistory::stackOrder();
    int keyWidth = 0;
    for (const int bin : order) {
        keyWidth = std::max(keyWidth, p.fontMetrics().horizontalAdvance(QString::fromStdString(DroughtOutlookHistory::label(bin, temperature))));
    }
    keyWidth += 26;
    const QRectF plot{44.0, 24.0, std::max(60.0, width() - 44.0 - keyWidth - 12.0), height() - 24.0 - 22.0 - 4.0};
    p.drawText(QRectF{4, 2, width() - 8.0, 18}, Qt::AlignLeft | Qt::AlignVCenter, p.fontMetrics().elidedText(title, Qt::ElideRight, width() - 8));
    for (int v = 0; v <= 100; v += 20) {
        const double y = plot.bottom() - v / 100.0 * plot.height();
        p.setPen(palette().color(QPalette::WindowText));
        p.drawText(QRectF{0, y - 8, plot.left() - 4, 16}, Qt::AlignRight | Qt::AlignVCenter, QString::number(v));
    }
    if (days.empty()) {
        p.setPen(palette().color(QPalette::WindowText));
        p.drawText(plot, Qt::AlignCenter, "Loading the outlooks...");
        return;
    }
    const double bar = plot.width() / static_cast<double>(days.size());
    for (size_t i = 0; i < days.size(); i++) {
        double covered = 0.0;
        for (int c = 1; c < 16; c++) {
            covered += days[i].pct[static_cast<size_t>(c)];
        }
        if (covered <= 0.0) {
            continue;
        }
        double from = plot.bottom();
        for (const int bin : order) {
            const double height = days[i].pct[static_cast<size_t>(bin)] / covered * plot.height();
            if (height <= 0.0) {
                continue;
            }
            const QRectF r{plot.left() + static_cast<double>(i) * bar, from - height, std::max(1.0, bar), height};
            p.fillRect(r, outlookColor(bin, temperature));
            from -= height;
        }
    }
    p.setPen(QColor{128, 128, 128});
    p.setBrush(Qt::NoBrush);
    p.drawRect(plot);
    p.setPen(palette().color(QPalette::WindowText));
    const size_t every = std::max<size_t>(1, days.size() / 6);
    for (size_t i = 0; i < days.size(); i += every) {
        p.drawText(QRectF{plot.left() + (static_cast<double>(i) + 0.5) * bar - 34, plot.bottom() + 3, 68, 14}, Qt::AlignHCenter, days[i].issued.toString("MMM d"));
    }
    double y = plot.top() + 2.0;
    for (auto it = order.rbegin(); it != order.rend(); ++it) {   // the key: the most above at the top, as the bars are
        p.fillRect(QRectF{plot.right() + 10.0, y + 1.0, 14.0, 10.0}, outlookColor(*it, temperature));
        p.setPen(palette().color(QPalette::WindowText));
        p.drawText(QPointF{plot.right() + 28.0, y + 10.0}, QString::fromStdString(DroughtOutlookHistory::label(*it, temperature)));
        y += 15.0;
    }
}

DroughtViewer::DroughtViewer(Window * parent)
    : Window{parent}
    , comboWeek{this}
    , comboCompare{this, {"This week only", "Change since 1 week earlier", "Change since 2 weeks earlier", "Change since 4 weeks earlier", "Change since 8 weeks earlier", "Change since 12 weeks earlier",
                          "Change since 26 weeks earlier", "Change since 52 weeks earlier"}}
    , textMonitor{this, ""}
    , outlookImage{this}
    , comboKind{this, {"Average temperature, departure", "Maximum temperature, departure", "Minimum temperature, departure", "Rain, departure from normal", "Rain, percent of normal", "Rain, total (MRMS radar and gauges)"}}
    , comboPeriod{this, {"Last 7 days", "Last 14 days", "Last 30 days", "Last 60 days", "Last 90 days", "This month so far", "Last month", "Last 6 months", "Last 9 months", "Last 12 months"}}
    , comboOutlook{this}
    , comboOutlookKind{this, {"6-10 day temperature", "8-14 day temperature", "6-10 day precipitation", "8-14 day precipitation"}}
    , comboOutlookRange{this, {"Last 30 days", "Last 60 days", "Last 90 days", "Last 120 days", "Last 180 days", "Last 365 days", "Last 2 years", "Last 5 years"}}
    , comboDailyElement{this, {"Maximum temperature", "Minimum temperature"}}
    , comboDailySmooth{this, {"Daily values", "7-day mean", "14-day mean", "30-day mean"}}
    , comboDailyPeriod{this, {"This year", "Last 12 months", "Last year"}}
    , textDaily{this}
    , comboHistory{this, {"Rain: departure from normal", "Rain: percent of normal", "Rain: rank among the years", "Temperature: departure from normal", "Temperature: rank among the years", "Drought: share of the area in D1 or worse", "Drought: severity and coverage index"}}
    , textHistory{this, ""}
    , comboMetric{this, {"Area numbers: rain", "Area numbers: temperature"}}
    , textPrecip{this, ""}
    , textOutlook{this, ""}
    , comboCropItem{this}
    , comboCropFrom{this}
    , comboCropTo{this}
    , textCrops{this, ""}
    , states{std::make_shared<std::vector<UtilityDrought::Area>>()}
    , counties{std::make_shared<std::vector<UtilityDrought::Area>>()}
    , offices{std::make_shared<std::vector<UtilityDrought::Area>>()}
    , spc{std::make_shared<std::vector<UtilityDrought::Area>>()}
    , meso{std::make_shared<std::vector<UtilityDrought::Area>>()}
{
    setTitle("Drought");
    // above the tabs: the area and the weeks, for all of them
    buttonArea = UiStandards::button(this, "Area: Contiguous United States  \xE2\x96\xBE");
    QObject::connect(buttonArea, &QPushButton::clicked, this, [this] { chooseArea(); });
    rowTop.addWidgetReal(buttonArea);
    std::vector<std::string> weeks{"Latest week"};
    for (int back = 0; back < 104; back++) {
        weeks.push_back("Week of " + QDate::fromString(QString::fromStdString(mapDate(back)), "yyyyMMdd").toString("MMMM d, yyyy").toStdString());
    }
    comboWeek.setList(weeks);
    rowTop.addWidget(comboWeek);
    rowTop.addWidget(comboCompare);
    rowTop.addStretch();
    box.addLayout(rowTop);

    tabs = new QTabWidget{this};
    // tab 1: the map beside the numbers
    auto * monitorPage = new QWidget{tabs};
    auto * monitorColumn = new QVBoxLayout{monitorPage};
    monitorColumn->setContentsMargins(4, 4, 4, 4);
    monitorColumn->addWidget(textMonitor.getView());
    auto * split = new QSplitter{Qt::Horizontal, monitorPage};
    map = new DroughtMap{split};
    auto * side = new QWidget{split};
    auto * sideColumn = new QVBoxLayout{side};
    sideColumn->setContentsMargins(0, 0, 0, 0);
    table = new QTableWidget{0, 4, side};
    offerPicture(table, "drought_summary_table");
    table->setProperty("credit", monitorCredit());
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setSelectionMode(QAbstractItemView::NoSelection);
    table->verticalHeader()->hide();
    table->horizontalHeader()->setStretchLastSection(true);
    table->setMaximumHeight(240);
    sideColumn->addWidget(table);
    chart = new DroughtChart{side};
    {
        auto * saves = new QHBoxLayout;
        auto * saveChart = UiStandards::button(side, "Save chart...", "Save the weekly chart");
        auto * saveMap = UiStandards::button(side, "Save the map...");
        QObject::connect(saveChart, &QPushButton::clicked, this, [this] { savePicture(chart, "drought_share_by_week"); });
        QObject::connect(saveMap, &QPushButton::clicked, this, [this] { savePicture(map, "drought_map"); });
        saves->addWidget(saveChart);
        saves->addWidget(saveMap);
        saves->addStretch();
        sideColumn->addLayout(saves);
    }
    sideColumn->addWidget(chart);
    offerPicture(map, "drought_map");
    map->setProperty("credit", monitorCredit());
    split->addWidget(map);
    split->addWidget(side);
    split->setStretchFactor(0, 3);
    split->setStretchFactor(1, 2);
    split->setSizes({860, 560});
    monitorColumn->addWidget(split, 1);
    tabs->addTab(monitorPage, "Drought Monitor");
    // tabs 2 and 3: the Climate Prediction Center's pictures
    const auto page = [this] (const QString& name, HBox& row, ZoomImage& image, Text& status) {
        auto * widget = new QWidget{tabs};
        auto * column = new QVBoxLayout{widget};
        column->setContentsMargins(4, 4, 4, 4);
        row.addStretch();
        column->addLayout(row.getView());
        column->addWidget(status.getView());
        image.setMinimumHeight(380);
        column->addWidget(&image, 1);
        tabs->addTab(widget, name);
    };
    rowPrecip.addWidget(comboKind);
    rowPrecip.addWidget(comboPeriod);
    rowPrecip.addWidget(comboMetric);
    rowOutlook.addWidget(comboOutlook);
    {   // the precipitation tab: the national pictures above, the area's rain month by month below
        auto * widget = new QWidget{tabs};
        auto * column = new QVBoxLayout{widget};
        column->setContentsMargins(4, 4, 4, 4);
        rowPrecip.addStretch();
        column->addLayout(rowPrecip.getView());
        column->addWidget(textPrecip.getView());
        auto * vertical = new QSplitter{Qt::Vertical, widget};
        precipMap = new DroughtMap{vertical};
        precipMap->setMinimumHeight(320);
        precipMap->setBackdrop(Coast::worldLines());
        vertical->addWidget(precipMap);
        auto * panel = new QWidget{vertical};
        auto * panelRow = new QHBoxLayout{panel};
        panelRow->setContentsMargins(0, 0, 0, 0);
        precipTable = new QTableWidget{0, 5, panel};
        precipTable->setHorizontalHeaderLabels({"Month", "Rain", "Normal", "Departure", "Of normal"});
        precipTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
        precipTable->setSelectionMode(QAbstractItemView::NoSelection);
        precipTable->verticalHeader()->hide();
        precipTable->horizontalHeader()->setStretchLastSection(true);
        precipBars = new PrecipBars{panel};
        panelRow->addWidget(precipTable, 2);
        panelRow->addWidget(precipBars, 3);
        offerPicture(precipTable, "drought_normals_table");
        precipTable->setProperty("credit", normalsCredit());
        precipMap->setProperty("credit", normalsCredit());
        vertical->addWidget(panel);
        vertical->setStretchFactor(0, 5);
        vertical->setStretchFactor(1, 2);
        vertical->setSizes({700, 280});
        column->addWidget(vertical, 1);
        tabs->addTab(widget, "Normals");   // rain and temperature against the normal
    }
    page("Outlooks and soil moisture", rowOutlook, outlookImage, textOutlook);
    if (auto * column = qobject_cast<QVBoxLayout *>(tabs->widget(tabs->count() - 1)->layout())) {   // the soil moisture grids are drawn on a map of their own over the picture's place
        soilMap = new DroughtMap{tabs->widget(tabs->count() - 1)};
        soilMap->setProperty("credit", cpcCredit());
        soilMap->setMinimumHeight(380);
        soilMap->setBackdrop(Coast::worldLines());
        soilMap->hide();
        column->addWidget(soilMap, 1);
    }
    {   // the history tab: one column of the area's history file as a chart
        auto * widget = new QWidget{tabs};
        auto * column = new QVBoxLayout{widget};
        column->setContentsMargins(4, 4, 4, 4);
        auto * row = new QHBoxLayout;
        row->addWidget(comboHistory.getView());
        auto * exportButton = UiStandards::button(widget, "Export CSV...", "Export the table as a CSV file");
        QObject::connect(exportButton, &QPushButton::clicked, this, [this] { exportHistory(); });
        row->addWidget(exportButton);
        auto * pictureButton = UiStandards::button(widget, "Save picture...", "Save the chart as a picture");
        QObject::connect(pictureButton, &QPushButton::clicked, this, [this] { savePicture(historyChart, "drought_history"); });
        row->addWidget(pictureButton);
        row->addStretch();
        column->addLayout(row);
        textHistory.getView()->setWordWrap(true);
        textHistory.getView()->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
        column->addWidget(textHistory.getView());
        historyChart = new HistoryChart{widget};
        column->addWidget(historyChart, 1);
        tabs->addTab(widget, "History");
    }
    {   // the crops tab: how much of each commodity lies in drought on the week's map, the way the Department of Agriculture's weekly "Agriculture in Drought" figures are made
        auto * widget = new QWidget{tabs};
        auto * column = new QVBoxLayout{widget};
        column->setContentsMargins(4, 4, 4, 4);
        textCrops.getView()->setWordWrap(true);
        textCrops.getView()->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
        column->addWidget(textCrops.getView());
        auto * notice = new QLabel{nassNotice() + "  The shares are wxqt's own calculation, not NASS figures.", widget};
        notice->setWordWrap(true);
        auto noticeFont = notice->font();
        noticeFont.setPointSizeF(noticeFont.pointSizeF() * 0.85);
        notice->setFont(noticeFont);
        column->addWidget(notice);
        cropsTable = new QTableWidget{0, 7, widget};
        cropsTable->setHorizontalHeaderLabels({"Commodity", "D0 or worse", "D1 or worse", "D2 or worse", "D3 or worse", "D4", "D1 on the week"});
        cropsTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
        cropsTable->setSelectionMode(QAbstractItemView::NoSelection);
        cropsTable->verticalHeader()->hide();
        cropsTable->horizontalHeader()->setStretchLastSection(true);
        offerPicture(cropsTable, "drought_crops_table");
        cropsTable->setMinimumHeight(260);
        column->addWidget(cropsTable, 3);
        {   // the line: one commodity over a range of weeks, for the area chosen above
            std::vector<std::string> names, weeksList;
            for (const auto& commodity : DroughtCrops::commodities()) {
                names.push_back(commodity.name);
            }
            comboCropItem.setList(names);
            for (int back = 0; back < 1380; back++) {   // (the Monitor's maps go back to January 2000)
                weeksList.push_back("Week of " + QDate::fromString(QString::fromStdString(mapDate(back)), "yyyyMMdd").toString("MMM d, yyyy").toStdString());
            }
            comboCropFrom.setList(weeksList);
            comboCropTo.setList(weeksList);
            comboCropFrom.setIndex(52);
            auto * row = new QHBoxLayout;
            row->addWidget(comboCropItem.getView());
            row->addWidget(new QLabel{"from", widget});
            row->addWidget(comboCropFrom.getView());
            row->addWidget(new QLabel{"to", widget});
            row->addWidget(comboCropTo.getView());
            row->addStretch();
            column->addLayout(row);
            cropsChart = new DroughtChart{widget};
            cropsChart->setMinimumHeight(220);
            column->addWidget(cropsChart, 2);
        }
        tabs->addTab(widget, "Crops");
    }
    {   // the daily tab: each day's temperature against the normal, smoothed over a number of days
        auto * widget = new QWidget{tabs};
        auto * column = new QVBoxLayout{widget};
        column->setContentsMargins(4, 4, 4, 4);
        auto * row = new QHBoxLayout;
        comboDailySmooth.setIndex(3);
        row->addWidget(comboDailyElement.getView());
        row->addWidget(comboDailySmooth.getView());
        row->addWidget(comboDailyPeriod.getView());
        auto * pictureButton = UiStandards::button(widget, "Save picture...", "Save the chart as a picture");
        QObject::connect(pictureButton, &QPushButton::clicked, this, [this] { savePicture(dailyChart, "drought_daily"); });
        row->addWidget(pictureButton);
        row->addStretch();
        column->addLayout(row);
        textDaily.getView()->setWordWrap(true);
        textDaily.getView()->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
        column->addWidget(textDaily.getView());
        dailyChart = new DailyChart{widget};
        dailyChart->setProperty("credit", dailyCredit());
        column->addWidget(dailyChart, 1);
        tabs->addTab(widget, "Daily");
        comboDailyElement.connect([this] { loadDaily(); });
        comboDailySmooth.connect([this] { loadDaily(); });
        comboDailyPeriod.connect([this] { loadDaily(); });
    }
    {   // the CPC outlooks tab: how much of the area lies in each category of the 6-10 and 8-14 day outlooks, outlook by outlook
        auto * widget = new QWidget{tabs};
        auto * column = new QVBoxLayout{widget};
        column->setContentsMargins(4, 4, 4, 4);
        auto * row = new QHBoxLayout;
        comboOutlookRange.setIndex(3);
        row->addWidget(comboOutlookKind.getView());
        row->addWidget(comboOutlookRange.getView());
        auto * pictureButton = UiStandards::button(widget, "Save picture...", "Save the chart as a picture");
        QObject::connect(pictureButton, &QPushButton::clicked, this, [this] { savePicture(outlookBars, "drought_cpc_outlooks"); });
        row->addWidget(pictureButton);
        row->addStretch();
        column->addLayout(row);
        outlookBars = new OutlookBars{widget};
        column->addWidget(outlookBars, 1);
        tabs->addTab(widget, "CPC outlooks");
        comboOutlookKind.connect([this] { loadOutlookHistory(); });
        comboOutlookRange.connect([this] { loadOutlookHistory(); });
    }
    box.addWidgetReal(tabs, 1, Qt::Alignment{});
    box.addWidgetReal(new ActivityLabel{this});
    box.getAndShow(this);

    const std::string cpc = "https://www.cpc.ncep.noaa.gov/products/";
    const std::string gis = "https://ftp.cpc.ncep.noaa.gov/GIS/USDM_Products/";
    outlooks = {{"Drought outlook, this month (CPC; zoomable)", cpc + "expert_assessment/mdohomeweb.png", "", "mdo"},
                {"Drought outlook, the season (CPC; zoomable)", cpc + "expert_assessment/sdohomeweb.png", "", "sdo"},
                {"Soil moisture percentile, ensemble, latest day (CPC; zoomable)", cpc + "Drought/Figures/smp/ens.png", cpc + "Drought/Figures/smp/ens.tif"},
                {"Soil moisture percentile, ensemble, last 7 days (CPC; zoomable)", cpc + "Drought/Figures/smp/ens_7.png", cpc + "Drought/Figures/smp/ens_7.tif"},
                {"Soil moisture percentile, ensemble, last 30 days (CPC; zoomable)", cpc + "Drought/Figures/smp/ens_30.png", cpc + "Drought/Figures/smp/ens_30.tif"},
                {"Evaporative demand (EDDI), last 1 week (CPC; zoomable)", "", "eddi:" + gis + "EDDI/EDDI_Weekly_TIFFS.zip|EDDI_ETrs_01wk.tif"},
                {"Evaporative demand (EDDI), last 4 weeks (CPC; zoomable)", "", "eddi:" + gis + "EDDI/EDDI_Weekly_TIFFS.zip|EDDI_ETrs_04wk.tif"},
                {"Evaporative demand (EDDI), last 12 weeks (CPC; zoomable)", "", "eddi:" + gis + "EDDI/EDDI_Weekly_TIFFS.zip|EDDI_ETrs_12wk.tif"},
                {"Evaporative demand (EDDI), last 3 months (CPC; zoomable)", "", "eddi:" + gis + "EDDI/EDDI_Monthly_TIFFS.zip|EDDI_ETrs_03mn.tif"},
                {"Evaporative demand (EDDI), last 12 months (CPC; zoomable)", "", "eddi:" + gis + "EDDI/EDDI_Monthly_TIFFS.zip|EDDI_ETrs_12mn.tif"},
                {"Soil moisture rank, daily (CPC leaky bucket)", cpc + "Soilmst_Monitoring/Figures/daily/curr.w.rank.daily.gif"},
                {"Standardized precipitation index, 3 months", cpc + "Drought/Figures/index/spi3.web.gif"},
                {"Standardized precipitation index, 6 months", cpc + "Drought/Figures/index/spi6.web.gif"},
                {"Standardized precipitation index, 12 months", cpc + "Drought/Figures/index/spi12.web.gif"},
                {"Standardized precipitation index, 24 months", cpc + "Drought/Figures/index/spi24.web.gif"}};
    std::vector<std::string> names;
    for (const auto& o : outlooks) {
        names.push_back(o.label);
    }
    comboOutlook.setList(names);
    comboWeek.connect([this] { refreshMonitor(); loadCrops(); });
    comboCropItem.connect([this] { loadCropsSeries(); });
    comboCropFrom.connect([this] { loadCropsSeries(); });
    comboCropTo.connect([this] { loadCropsSeries(); });
    comboCompare.connect([this] { refreshMonitor(); });
    comboKind.connect([this] { loadPrecip(); });
    comboPeriod.connect([this] { loadPrecip(); });
    comboOutlook.connect([this] { loadOutlook(); });
    comboMetric.connect([this] { loadPrecipArea(); });
    comboHistory.connect([this] { showHistory(); });
    loadAreas();
    loadPrecip();
    loadOutlook();
    loadCrops();
    loadCropsSeries();
    if (const auto env = qgetenv("WXQT_OUTLOOK"); !env.isEmpty()) {   // dev: the Outlooks tab's entry (the number in the list), set a moment after the window is up
        QTimer::singleShot(1500, this, [this, env] {
            comboOutlook.setIndex(env.toInt());
            loadOutlook();
        });
    }
    if (const auto env = qgetenv("WXQT_PICTURES"); !env.isEmpty()) {   // dev: after WXQT_WAIT seconds the pictures of the tabs are written to the folder (without the file dialog), then the program quits
        QTimer::singleShot(std::max(10, qEnvironmentVariableIntValue("WXQT_WAIT")) * 1000, this, [this, env] {
            const QString folder = QString::fromLocal8Bit(env);
            for (const auto& [widget, name] : std::vector<std::pair<QWidget *, QString>>{{cropsTable, "crops_table"}, {cropsChart, "crops_chart"}, {map, "monitor_map"}, {table, "monitor_table"}, {chart, "monitor_chart"},
                                                                                     {precipTable, "normals_table"}, {historyChart, "history"}, {dailyChart, "daily"}, {outlookBars, "cpc_outlooks"}}) {
                savePicture(widget, folder + "/" + name, true);
            }
            std::_Exit(0);
        });
    }
    if (const auto env = qgetenv("WXQT_NORMALS"); !env.isEmpty()) {   // dev: the Normals tab's map, "<measure 0-5>,<period 0-6>", set a moment after the window is up
        QTimer::singleShot(1500, this, [this, env] {
            const auto parts = env.split(',');
            comboKind.setIndex(parts.value(0).toInt());
            comboPeriod.setIndex(parts.value(1).toInt());
            loadPrecip();
        });
    }
}

// the date (yyyymmdd) of the Tuesday `weeksBack` weeks before the newest map that is out
std::string DroughtViewer::mapDate(int weeksBack) const {
    auto day = QDate::currentDate();
    while (day.dayOfWeek() != 2) {   // back to a Tuesday
        day = day.addDays(-1);
    }
    if (QDate::currentDate().daysTo(day) > -2) {   // the map for a Tuesday comes out on the Thursday after
        day = day.addDays(-7);
    }
    return day.addDays(-7 * weeksBack).toString("yyyyMMdd").toStdString();
}

// the shapes of the states (the land, and the areas to choose) and the counties, from the Census Bureau: kept for good after the first time
void DroughtViewer::loadAreas() {
    struct Loaded {
        std::vector<UtilityDrought::Area> states, counties, offices;
    };
    auto loaded = std::make_shared<Loaded>();
    new FutureVoid{this, [loaded] {
                       std::string error;
                       UtilityDrought::parseAreas(census(false), false, false, loaded->states, error);
                       UtilityDrought::parseAreas(census(true), true, false, loaded->counties, error);
                       // the weather service's county warning areas: the boundary file is 19 MB, so the thinned shapes are kept for good after the first time
                       const PermanentCache store{"drought"};
                       const std::string kept = "nws_forecast_offices_v1.bin";
                       if (!store.has(kept) || !UtilityDrought::deserialize(store.read(kept), loaded->offices)) {
                           loaded->offices.clear();
                           const auto page = URL::getBytes("https://www.weather.gov/gis/CWABounds").toStdString();
                           const auto file = UtilityDrought::newestWarningAreaFile(page);
                           if (!file.empty()) {
                               const auto zip = URL::getBytes("https://www.weather.gov/source/gis/Shapefiles/WSOM/" + file).toStdString();
                               UtilityDrought::parseWarningAreas(zip, [] (const std::string& code) {
                                   if (!WfoSites::sites) {
                                       return std::string{};
                                   }
                                   const auto found = WfoSites::sites->byCode.find(code);
                                   if (found == WfoSites::sites->byCode.end()) {
                                       return std::string{};
                                   }
                                   // "MO, Kansas City" -> "Kansas City MO", with the city's initials for a name of several words ("KC")
                                   const auto full = found->second->fullName;
                                   const auto comma = full.find(", ");
                                   const auto city = comma == std::string::npos ? full : full.substr(comma + 2), state = comma == std::string::npos ? std::string{} : full.substr(0, comma);
                                   std::string initials;
                                   bool word = true;
                                   for (const char ch : city) {
                                       if (ch == ' ' || ch == '/') {
                                           word = true;
                                       } else if (word && std::isalpha(static_cast<unsigned char>(ch))) {
                                           initials += static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
                                           word = false;
                                       }
                                   }
                                   return city + (state.empty() ? "" : " " + state) + (initials.size() >= 2 ? "|" + initials : std::string{});
                               }, loaded->offices, error);
                               if (!loaded->offices.empty()) {
                                   store.write(kept, UtilityDrought::serialize(loaded->offices));
                               }
                           }
                       }
                   },
                   [this, loaded] {
                       if (closed) {
                           return;
                       }
                       *states = std::move(loaded->states);
                       *counties = std::move(loaded->counties);
                       *offices = std::move(loaded->offices);
                       *meso = UtilityDrought::spcMesoanalysisSectors();
                       map->setLand(states);
                       map->setCounties(counties);
                       precipMap->setLand(states);
                       precipMap->setCounties(counties);
                       soilMap->setLand(states);
                       soilMap->setCounties(counties);
                       loadSpc();
                       if (const auto env = qgetenv("WXQT_HISTORY"); !env.isEmpty()) {   // dev: the history column to chart
                           comboHistory.setIndex(env.toInt());
                       }
                       if (const auto env = qgetenv("WXQT_METRIC"); !env.isEmpty()) {
                           comboMetric.setIndex(env.toInt());
                       }
                       if (const auto env = qgetenv("WXQT_COMPARE"); !env.isEmpty()) {   // dev: WXQT_COMPARE=<n> opens on that comparison, WXQT_AREA=<id> on that area ("08" Colorado)
                           comboCompare.setIndex(env.toInt());
                       }
                       if (const auto env = qgetenv("WXQT_AREA"); !env.isEmpty()) {
                           selectArea(env.toStdString());
                           return;
                       }
                       refreshMonitor();
                       loadPrecipArea();
                       updateHistory();
                       loadOutlookHistory();
                       loadDaily();
                       if (qEnvironmentVariableIsSet("WXQT_PICKAREA")) {   // dev: open the area picker
                           chooseArea();
                       }
                   }};
}

// the name of what is chosen: one area's own, or the several states together
static std::string nameOf(const std::vector<UtilityDrought::Area>& areas) {
    if (areas.size() > 4) {
        return std::to_string(areas.size()) + " states";
    }
    std::string out;
    for (size_t i = 0; i < areas.size(); i++) {
        out += (i == 0 ? "" : i + 1 == areas.size() ? " and " : ", ") + areas[i].name;
    }
    return out;
}

// a state's size, for the share it has in a figure of several: the cells of a 0.05 degree grid inside it (the mask the drought shares use), narrower to the north
static double sizeOf(const UtilityDrought::Area& area) {
    UtilityDrought::Raster like;
    like.west = area.west;
    like.north = area.north;
    like.step = 0.05;
    like.columns = std::max(1, static_cast<int>(std::ceil((area.east - area.west) / like.step)));
    like.rows = std::max(1, static_cast<int>(std::ceil((area.north - area.south) / like.step)));
    const auto inside = UtilityDrought::mask(like, {area});
    double total = 0.0;
    for (int y = 0; y < like.rows; y++) {
        const double width = std::cos((like.north - (y + 0.5) * like.step) * 3.14159265358979 / 180.0);
        for (int x = 0; x < like.columns; x++) {
            total += inside[static_cast<size_t>(y) * static_cast<size_t>(like.columns) + static_cast<size_t>(x)] != 0 ? width : 0.0;
        }
    }
    return total;
}

std::vector<UtilityDrought::Area> DroughtViewer::selectedAreas() const {
    std::vector<UtilityDrought::Area> out;
    if (areaId == "US") {
        return *states;   // every contiguous state
    }
    if (areaId.compare(0, 2, "S:") == 0) {   // several states: "S:05+22+28"
        const auto ids = QString::fromStdString(areaId.substr(2)).split('+');
        for (const auto& a : *states) {
            if (ids.contains(QString::fromStdString(a.id))) {
                out.push_back(a);
            }
        }
        return out.empty() ? *states : out;
    }
    for (const auto& list : {states.get(), counties.get(), offices.get(), spc.get(), meso.get()}) {
        for (const auto& a : *list) {
            if (a.id == areaId) {
                out.push_back(a);
                return out;
            }
        }
    }
    return *states;
}

void DroughtViewer::chooseArea() {
    if (picker) {
        picker->raise();
        picker->activateWindow();
        return;
    }
    loadSpc();   // fresh for the next time the picker opens (the discussions and watches change through the day)
    std::vector<ProductPicker::Entry> entries{{"US", "Contiguous United States", "Nation"}, {"SEVERAL", "Several states together...", "Nation"}};
    for (const auto& s : *states) {
        entries.push_back({s.id, s.name, "States"});
    }
    for (const auto& o : *offices) {
        entries.push_back({o.id, o.name, "NWS forecast offices"});
    }
    for (const auto& s : *spc) {
        entries.push_back({s.id, s.name, s.group});
    }
    for (const auto& s : *meso) {
        entries.push_back({s.id, s.name, s.group});
    }
    for (const auto& c : *counties) {
        entries.push_back({c.id, c.name, c.group + " counties"});
    }
    picker = new ProductPicker{this, "Drought", entries, areaId, {}, {}, {}};
    picker->setWording("areas", "Show this area");
    picker->resize(380, 600);
    picker->onPick = [this] (const std::string& id) {
        if (id == "SEVERAL") {
            QTimer::singleShot(0, this, [this] { chooseStates(); });   // (after the picker has closed)
        } else {
            selectArea(id);
        }
    };
    picker->show();
}

// several states ticked from a list: the map outlines them together and the numbers are for all of them
void DroughtViewer::chooseStates() {
    QDialog dialog{this};
    dialog.setWindowTitle("Several states");
    auto * column = new QVBoxLayout{&dialog};
    auto * list = new QListWidget{&dialog};
    const auto now = areaId == "US" ? std::vector<UtilityDrought::Area>{} : selectedAreas();   // (what is chosen starts ticked)
    auto sorted = *states;
    std::sort(sorted.begin(), sorted.end(), [] (const auto& a, const auto& b) { return a.name < b.name; });
    for (const auto& s : sorted) {
        auto * item = new QListWidgetItem{QString::fromStdString(s.name), list};
        item->setData(Qt::UserRole, QString::fromStdString(s.id));
        const bool on = std::any_of(now.begin(), now.end(), [&s] (const auto& a) { return a.id == s.id; });
        item->setFlags(Qt::ItemIsEnabled);
        item->setCheckState(on ? Qt::Checked : Qt::Unchecked);
    }
    QObject::connect(list, &QListWidget::itemClicked, &dialog, [] (QListWidgetItem * item) {   // a click anywhere on the line ticks it
        item->setCheckState(item->checkState() == Qt::Checked ? Qt::Unchecked : Qt::Checked);
    });
    column->addWidget(list);
    auto * buttons = new QDialogButtonBox{QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog};
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    column->addWidget(buttons);
    dialog.resize(320, 600);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    QStringList ids;
    for (int i = 0; i < list->count(); i++) {
        if (list->item(i)->checkState() == Qt::Checked) {
            ids << list->item(i)->data(Qt::UserRole).toString();
        }
    }
    if (!ids.empty()) {
        selectArea(ids.size() == 1 ? ids.front().toStdString() : "S:" + ids.join('+').toStdString());
    }
}

void DroughtViewer::selectArea(const std::string& id) {
    areaId = id;
    const auto areas = selectedAreas();
    std::string label = "Contiguous United States";
    if (id != "US" && !areas.empty()) {
        label = nameOf(areas);
    }
    buttonArea->setText(QString::fromStdString("Area: " + label) + "  \xE2\x96\xBE");
    map->setArea(id == "US" ? std::vector<UtilityDrought::Area>{} : areas, true);
    precipMap->setArea(id == "US" ? std::vector<UtilityDrought::Area>{} : areas, true);
    soilMap->setArea(id == "US" ? std::vector<UtilityDrought::Area>{} : areas, true);
    refreshMonitor();
    loadPrecipArea();
    updateHistory();
    loadDaily();
    loadCrops();
    loadCropsSeries();
    loadOutlookHistory();
}

// What the background work brings back for the Monitor tab
struct DroughtViewer::Result {
    std::shared_ptr<UtilityDrought::Monitor> monitor;                // the later week
    std::shared_ptr<DroughtMap::ChangeLayer> change;                 // null for one week
    UtilityDrought::Share later, earlier;
    bool compared{false};
    QDate laterDate, earlierDate;
    std::string error;
};

void DroughtViewer::refreshMonitor() {
    if (states->empty()) {
        return;   // the boundaries are not in yet: loadAreas() comes back here
    }
    const int mine = ++monitorGeneration;
    static const int weeksBack[] = {0, 1, 2, 4, 8, 12, 26, 52};
    const int week = std::max(0, comboWeek.getIndex()) == 0 ? 0 : comboWeek.getIndex() - 1;   // the latest, or one of the weeks listed
    const int compare = weeksBack[std::clamp(comboCompare.getIndex(), 0, 7)];
    textMonitor.setText(std::string{"Loading the Drought Monitor..."});
    const auto areas = selectedAreas();
    const auto date = mapDate(week), earlierDate = mapDate(week + compare);
    const bool latest = comboWeek.getIndex() <= 0;
    auto result = std::make_shared<Result>();
    const auto box = boxFor(areas, areaId == "US", 0.04, 260);
    new FutureVoid{this, [result, areas, date, earlierDate, compare, latest, box] {
                       std::string error;
                       auto later = std::make_shared<UtilityDrought::Monitor>();
                       if (!loadMonitor(date, *later, error)) {
                           // the newest map is not out yet (the Thursday release): the week before
                           if (!latest || !loadMonitor(mapDateBefore(date), *later, error)) {
                               result->error = error;
                               return;
                           }
                       }
                       result->monitor = later;
                       result->laterDate = later->valid;
                       const auto raster = UtilityDrought::rasterize(*later, box.west, box.south, box.east, box.north, box.step);
                       const auto mask = UtilityDrought::mask(raster, areas);
                       result->later = UtilityDrought::share(raster, mask);
                       if (compare > 0) {
                           UtilityDrought::Monitor before;
                           const auto when = latest ? QDate{later->valid}.addDays(-7 * compare).toString("yyyyMMdd").toStdString() : earlierDate;
                           if (!loadMonitor(when, before, error)) {
                               result->error = error;
                               return;
                           }
                           const auto rasterBefore = UtilityDrought::rasterize(before, box.west, box.south, box.east, box.north, box.step);
                           result->earlier = UtilityDrought::share(rasterBefore, mask);
                           result->earlierDate = before.valid;
                           result->compared = true;
                           auto layer = std::make_shared<DroughtMap::ChangeLayer>();
                           layer->moved = UtilityDrought::change(rasterBefore, raster);
                           layer->columns = raster.columns;
                           layer->rows = raster.rows;
                           layer->west = raster.west;
                           layer->north = raster.north;
                           layer->step = raster.step;
                           layer->image = QImage{raster.columns, raster.rows, QImage::Format_ARGB32};
                           layer->image.fill(Qt::transparent);
                           static const QRgb colors[9] = {qRgb(8, 48, 107), qRgb(8, 48, 107), qRgb(49, 130, 189), qRgb(158, 202, 225), 0, qRgb(253, 174, 107), qRgb(230, 85, 13), qRgb(166, 54, 3), qRgb(166, 54, 3)};
                           for (int y = 0; y < raster.rows; y++) {
                               auto * line = reinterpret_cast<QRgb *>(layer->image.scanLine(y));
                               for (int x = 0; x < raster.columns; x++) {
                                   const size_t i = static_cast<size_t>(y) * static_cast<size_t>(raster.columns) + static_cast<size_t>(x);
                                   const int moved = layer->moved[i];
                                   if (moved != 0 && mask[i]) {
                                       line[x] = colors[std::clamp(moved, -4, 4) + 4] | 0xd8000000u;
                                   } else {
                                       layer->moved[i] = mask[i] ? static_cast<int8_t>(moved) : static_cast<int8_t>(0);
                                   }
                               }
                           }
                           result->change = layer;
                       }
                   },
                   [this, result, mine] {
                       if (closed || mine != monitorGeneration) {
                           return;
                       }
                       if (!result->monitor) {
                           textMonitor.setText("The Drought Monitor could not be had: " + result->error);
                           return;
                       }
                       map->setMonitor(result->monitor);
                       map->setChange(result->change);
                       const QString credit = "U.S. Drought Monitor (National Drought Mitigation Center at the University of Nebraska-Lincoln, USDA and NOAA), drawn from its KMZ.";
                       QString what = "Valid " + result->laterDate.toString("MMMM d, yyyy");
                       if (result->compared) {
                           what += ", changed since " + result->earlierDate.toString("MMMM d, yyyy");
                       } else if (!result->error.empty()) {   // (the comparison was asked for and the earlier map could not be had: said, not silently the map of the week alone)
                           what += " (the earlier map could not be had: " + QString::fromStdString(result->error) + ")";
                       }
                       textMonitor.setText((what + ".  " + credit).toStdString());
                       map->setPictureCaption("U.S. Drought Monitor: " + (areaId == "US" || selectedAreas().empty() ? QString{"the contiguous United States"} : QString::fromStdString(nameOf(selectedAreas()))) + "\n" + what);
                       // the table: the share of the area in each category, then and now
                       const int rows = 7;
                       table->setRowCount(rows);
                       table->setColumnCount(result->compared ? 4 : 2);
                       table->setHorizontalHeaderLabels(result->compared ? QStringList{"Share of the area", result->earlierDate.toString("MMM d"), result->laterDate.toString("MMM d"), "Change"}
                                                                          : QStringList{"Share of the area", result->laterDate.toString("MMM d")});
                       const QString labels[rows] = {"No drought", "D0 or worse (abnormally dry)", "D1 or worse (moderate)", "D2 or worse (severe)", "D3 or worse (extreme)", "D4 (exceptional)",
                                                     "Severity and coverage index (0-500)"};
                       const auto value = [] (const UtilityDrought::Share& s, int row) { return row == 0 ? s.none : row == 6 ? s.dsci() : s.atLeast[row - 1]; };
                       for (int r = 0; r < rows; r++) {
                           const auto cell = [r, &value] (const UtilityDrought::Share& s) { return QString::number(value(s, r), 'f', r == 6 ? 0 : 1) + (r == 6 ? "" : "%"); };
                           table->setItem(r, 0, new QTableWidgetItem{labels[r]});
                           if (result->compared) {
                               table->setItem(r, 1, new QTableWidgetItem{cell(result->earlier)});
                               table->setItem(r, 2, new QTableWidgetItem{cell(result->later)});
                               const double delta = value(result->later, r) - value(result->earlier, r);
                               const bool worse = r == 0 ? delta < 0 : delta > 0;   // less "no drought" is worse
                               auto * item = new QTableWidgetItem{QString{delta > 0 ? "+" : ""} + QString::number(delta, 'f', r == 6 ? 0 : 1) + (r == 6 ? "" : " pts") + (std::abs(delta) < 0.05 ? "" : delta > 0 ? "  \xE2\x96\xB2" : "  \xE2\x96\xBC")};
                               item->setForeground(std::abs(delta) < 0.05 ? QBrush{} : worse ? QBrush{QColor{"#c0392b"}} : QBrush{QColor{"#2b6cb0"}});
                               table->setItem(r, 3, item);
                           } else {
                               table->setItem(r, 1, new QTableWidgetItem{cell(result->later)});
                           }
                       }
                       table->resizeColumnsToContents();
                       loadSeries();
                   }};
}

// The share of the area in each category over the last months: the country from the Monitor's statistics (one request), another area from the shapes of every second week
// (the maps are kept for good once had, so the chart fills in faster each time).
void DroughtViewer::loadSeries() {
    const int mine = ++seriesGeneration;
    const QString label = areaId == "US" ? "The contiguous U.S." : QString::fromStdString(selectedAreas().empty() ? areaId : nameOf(selectedAreas()));
    const QString title = label + " in drought, by week (% of area)";
    {
        const std::lock_guard lock{seriesMutex};
        series.clear();
    }
    chart->setWeeks({}, title);
    if (areaId == "US") {
        const auto end = QDate::currentDate(), start = end.addDays(-370);
        const std::string url = "https://usdmdataservices.unl.edu/api/USStatistics/GetDroughtSeverityStatisticsByAreaPercent?aoi=conus&startdate=" + start.toString("M/d/yyyy").toStdString() +
            "&enddate=" + end.toString("M/d/yyyy").toStdString() + "&statisticsType=1";
        new FutureText{this, url, [this, mine, title] (std::string text) {
            if (closed || mine != seriesGeneration) {
                return;
            }
            std::vector<DroughtChart::Week> weeks;
            for (const auto& line : QString::fromStdString(text).split('\n', Qt::SkipEmptyParts)) {
                const auto cells = line.trimmed().split(',');
                if (cells.size() < 8) {
                    continue;
                }
                DroughtChart::Week w;
                w.date = QDate::fromString(cells[0], "yyyyMMdd");
                if (!w.date.isValid()) {
                    continue;
                }
                for (int c = 0; c < 5; c++) {
                    w.d[c] = cells[3 + c].toDouble();
                }
                weeks.push_back(w);
            }
            std::sort(weeks.begin(), weeks.end(), [] (const auto& a, const auto& b) { return a.date < b.date; });
            chart->setWeeks(weeks, title);
        }};
        return;
    }
    const auto areas = selectedAreas();
    const auto box = boxFor(areas, false, 0.08, 100);
    for (int back = 26; back >= 0; back -= 2) {   // every second week of the last half year, the oldest first
        const auto date = mapDate(back);
        new FutureVoid{this, [this, areas, date, mine, box] {
                           if (mine != seriesGeneration) {
                               return;
                           }
                           const NetManager::Scope background{NetManager::Priority::Background};
                           UtilityDrought::Monitor monitor;
                           std::string error;
                           if (!loadMonitor(date, monitor, error)) {
                               return;
                           }
                           const auto raster = UtilityDrought::rasterize(monitor, box.west, box.south, box.east, box.north, box.step);
                           const auto share = UtilityDrought::share(raster, UtilityDrought::mask(raster, areas));
                           DroughtChart::Week w;
                           w.date = monitor.valid;
                           for (int c = 0; c < 5; c++) {
                               w.d[c] = share.atLeast[c];
                           }
                           const std::lock_guard lock{seriesMutex};
                           if (mine == seriesGeneration) {
                               series.push_back(w);
                           }
                       },
                       [this, mine, title] {
                           if (closed || mine != seriesGeneration) {
                               return;
                           }
                           std::vector<DroughtChart::Week> weeks;
                           {
                               const std::lock_guard lock{seriesMutex};
                               weeks = series;
                           }
                           std::sort(weeks.begin(), weeks.end(), [] (const auto& a, const auto& b) { return a.date < b.date; });
                           chart->setWeeks(weeks, title);
                       }};
    }
}

// the SPC's mesoscale discussions and watches in force now, as areas (the same pages and polygons the severe dashboard reads)
void DroughtViewer::loadSpc() {
    auto found = std::make_shared<std::vector<UtilityDrought::Area>>();
    new FutureVoid{this, [found] {
                       const NetManager::Scope ahead{NetManager::Priority::Ahead};
                       {
                           const auto html = UtilityIO::getHtml(GlobalVariables::nwsSPCwebsitePrefix + "/products/md/");
                           std::string latLon, numbers;
                           for (const auto& number : UtilityString::parseColumn(html, "<strong><a href=./products/md/md.....html.>Mesoscale Discussion #(.*?)</a></strong>")) {
                               const auto padded = To::stringPadLeftZeros(To::Int(number), 4);
                               numbers += padded + ":";
                               latLon += PolygonWatch::storeWatchMcdLatLon(DownloadText::byProduct("SPCMCD" + padded));
                           }
                           for (auto& a : UtilityDrought::parseSpcPolygons(latLon, numbers, "MCD", "SPC Mesoscale Discussion", "SPC mesoscale discussions (in force now)")) {
                               found->push_back(std::move(a));
                           }
                       }
                       {
                           const auto html = UtilityIO::getHtml(GlobalVariables::nwsSPCwebsitePrefix + "/products/watch/");
                           std::string latLon, numbers;
                           for (const auto& number : UtilityString::parseColumn(html, "[om] Watch #([0-9]*?)</a>")) {
                               const auto padded = To::stringPadLeftZeros(number, 4);
                               numbers += padded + ":";
                               const auto text = UtilityIO::getHtml(GlobalVariables::nwsSPCwebsitePrefix + "/products/watch/wou" + padded + ".html");
                               latLon += PolygonWatch::storeWatchMcdLatLon(UtilityString::parseMultiLineLastMatch(text, GlobalVariables::pre2Pattern));
                           }
                           for (auto& a : UtilityDrought::parseSpcPolygons(latLon, numbers, "WW", "SPC Watch", "SPC watches (in force now)")) {
                               found->push_back(std::move(a));
                           }
                       }
                   },
                   [this, found] {
                       if (closed) {
                           return;
                       }
                       *spc = std::move(*found);   // the picker opened next lists them (one open now keeps what it had)
                       if (qEnvironmentVariableIsSet("WXQT_NETLOG")) {
                           for (const auto& a : *spc) {
                               fprintf(stderr, "spc area %s %s (%.2f..%.2f, %.2f..%.2f)\n", a.id.c_str(), a.name.c_str(), a.west, a.east, a.south, a.north);
                           }
                       }
                       if (areaId.compare(0, 2, "MC") == 0 || areaId.compare(0, 2, "WW") == 0) {
                           const bool still = std::any_of(spc->begin(), spc->end(), [this] (const auto& a) { return a.id == areaId; });
                           if (!still) {
                               buttonArea->setText(buttonArea->text() + "  (no longer in force)");
                           }
                       }
                   }};
}

// The area's rain by month over the last year, from the CPC's one degree analyses of the monthly totals and of how far each was from normal (the month so far from the day before)
void DroughtViewer::loadPrecipArea() {
    if (states->empty()) {
        return;
    }
    const int mine = ++precipAreaGeneration;
    const auto areas = selectedAreas();
    const bool country = areaId == "US";
    const auto box = boxFor(areas, country, 0.04, 260);
    const QString label = country ? "the contiguous U.S." : QString::fromStdString(areas.empty() ? areaId : nameOf(areas));
    const bool temperature = comboMetric.getIndex() == 1;
    auto rows = std::make_shared<std::vector<PrecipBars::Month>>();
    new FutureVoid{this, [rows, areas, box, temperature] {
                       const NetManager::Scope background{NetManager::Priority::Ahead};
                       UtilityDrought::Raster like;
                       like.west = box.west;
                       like.north = box.north;
                       like.step = box.step;
                       like.columns = std::max(1, static_cast<int>(std::ceil((box.east - box.west) / box.step)));
                       like.rows = std::max(1, static_cast<int>(std::ceil((box.north - box.south) / box.step)));
                       const auto mask = UtilityDrought::mask(like, areas);
                       const std::string base = "https://ftp.cpc.ncep.noaa.gov/GIS/USDM_Products/precip/";
                       const auto today = QDate::currentDate();
                       const auto row = [&] (const QString& label, const std::string& totalName, const std::string& totalUrl, const std::string& anomName, const std::string& anomUrl, bool partial, const std::string& rankName = {}, const std::string& rankUrl = {}) {
                           PrecipBars::Month m;
                           m.label = label;
                           m.partial = partial;
                           if (!rankName.empty()) {   // the percentile of the whole month (there is none for a month so far)
                               const double r = UtilityDrought::meanOver(precipField(rankName, rankUrl), like, mask);
                               m.rank = std::isnan(r) ? -1.0 : std::clamp(r, 0.0, 100.0);
                           }
                           const auto anomaly = precipField(anomName, anomUrl);
                           const double a = UtilityDrought::meanOver(anomaly, like, mask);
                           if (temperature) {   // the departure from normal, in degrees C; there is no total
                               m.ok = !std::isnan(a);
                               m.anomaly = a;
                               rows->push_back(m);
                               return;
                           }
                           const auto total = precipField(totalName, totalUrl);
                           const double t = UtilityDrought::meanOver(total, like, mask);
                           m.ok = !std::isnan(t) && !std::isnan(a) && !(partial && t - a < -1.0);   // the month so far: a departure that is more than the rain itself cannot be right (the daily analysis is not the monthly one): left out
                           m.total = std::max(0.0, t);
                           m.anomaly = a;
                           rows->push_back(m);
                       };
                       for (int back = 12; back >= 1; back--) {   // the last twelve whole months
                           const auto month = QDate{today.year(), today.month(), 1}.addMonths(-back);
                           const auto key = month.toString("yyyyMM").toStdString();
                           if (temperature) {
                               row(month.toString("MMM yy"), "", "", "t.anom." + key + ".tif", "https://ftp.cpc.ncep.noaa.gov/GIS/USDM_Products/temp/anom/monthly/t.anom." + key + ".tif", false, "t.rank." + key + ".tif",
                                   "https://ftp.cpc.ncep.noaa.gov/GIS/USDM_Products/temp/percentile/monthly/t.rank." + key + ".tif");
                           } else {
                               row(month.toString("MMM yy"), "p.full." + key + ".tif", base + "total/monthly/p.full." + key + ".tif", "p.anom." + key + ".tif", base + "anom/monthly/p.anom." + key + ".tif", false, "p.rank." + key + ".tif",
                                   base + "percentile/monthly/p.rank." + key + ".tif");
                           }
                       }
                       for (int back = 1; back <= 3 && today.day() > 1; back++) {   // this month so far: the newest day that has a file
                           const auto day = today.addDays(-back).toString("yyyyMMdd").toStdString();
                           const auto before = rows->size();
                           if (temperature) {
                               row(today.toString("MMM d") + " so far", "", "", "t.anom.1stday_month_" + day + ".tif", "https://ftp.cpc.ncep.noaa.gov/GIS/USDM_Products/temp/anom/daily/t.anom.1stday_month_" + day + ".tif", true);
                           } else {
                               row(today.toString("MMM d") + " so far", "p.full.1stday_month_" + day + ".tif", base + "total/daily/p.full.1stday_month_" + day + ".tif", "p.anom.1stday_month_" + day + ".tif",
                                   base + "anom/daily/p.anom.1stday_month_" + day + ".tif", true);
                           }
                           if (rows->back().ok) {
                               rows->back().label = "To " + QDate::fromString(QString::fromStdString(day), "yyyyMMdd").toString("MMM d");
                               break;
                           }
                           rows->resize(before);
                       }
                   },
                   [this, rows, mine, label, temperature] {
                       if (closed || mine != precipAreaGeneration) {
                           return;
                       }
                       const bool inches = UIPreferences::unitsF;
                       const double unit = temperature ? (inches ? 1.8 : 1.0) : (inches ? 1.0 / 25.4 : 1.0);
                       precipBars->setMonths(*rows, (temperature ? "Temperature over " + label + " compared with normal (departure, degrees " + (inches ? "F" : "C") + ")"
                                                                 : "Rain over " + label + " compared with normal (departure, " + (inches ? "inches" : "mm") + ")"), inches, temperature);
                       precipTable->setColumnCount(temperature ? 3 : 6);
                       precipTable->setHorizontalHeaderLabels(temperature ? QStringList{"Month", "Warmer (+) or cooler (-) than normal", "Rank"} : QStringList{"Month", "Rain", "Normal", "Departure", "Of normal", "Rank"});
                       precipTable->horizontalHeaderItem(temperature ? 2 : 5)->setToolTip(temperature ? "Where the month stands among the same month of every year on record: 100 is the warmest, 0 the coolest" :
                                                                                                         "Where the month stands among the same month of every year on record: 100 is the wettest, 0 the driest");
                       precipTable->setRowCount(static_cast<int>(rows->size()));
                       for (int r = 0; r < static_cast<int>(rows->size()); r++) {
                           const auto& m = (*rows)[static_cast<size_t>(r)];
                           const double normal = m.total - m.anomaly;
                           if (temperature) {
                               precipTable->setItem(r, 0, new QTableWidgetItem{m.label});
                               auto * item = new QTableWidgetItem{m.ok ? QString{"%1%2 degrees %3"}.arg(m.anomaly > 0 ? "+" : "").arg(m.anomaly * unit, 0, 'f', 1).arg(inches ? "F" : "C") : "-"};
                               item->setForeground(m.anomaly >= 0 ? QBrush{QColor{"#c0392b"}} : QBrush{QColor{"#2b6cb0"}});
                               precipTable->setItem(r, 1, item);
                               precipTable->setItem(r, 2, new QTableWidgetItem{m.rank >= 0 ? ordinal(m.rank) : "-"});
                               continue;
                           }
                           const auto number = [unit, inches] (double mm) { return QString::number(mm * unit, 'f', inches ? 2 : 0); };
                           precipTable->setItem(r, 0, new QTableWidgetItem{m.label});
                           precipTable->setItem(r, 1, new QTableWidgetItem{m.ok ? number(m.total) : "-"});
                           precipTable->setItem(r, 2, new QTableWidgetItem{m.ok ? number(normal) : "-"});
                           auto * departure = new QTableWidgetItem{m.ok ? QString{"%1%2"}.arg(m.anomaly > 0 ? "+" : "").arg(number(m.anomaly)) : "-"};
                           departure->setForeground(m.anomaly >= 0 ? QBrush{QColor{"#2f7d4b"}} : QBrush{QColor{"#a8651f"}});
                           precipTable->setItem(r, 3, departure);
                           precipTable->setItem(r, 4, new QTableWidgetItem{m.ok && normal > 1.0 ? QString::number(m.total / normal * 100.0, 'f', 0) + "%" : "-"});
                           precipTable->setItem(r, 5, new QTableWidgetItem{m.rank >= 0 ? ordinal(m.rank) : "-"});
                       }
                       precipTable->resizeColumnsToContents();
                   }};
}

// The Crops tab's line: the commodity's share of the production in D0 or worse ... D4 for the area chosen above the tabs, one point a week over the range chosen (from the older week to the
// newer: either way round). Each week's county shares are kept (DroughtCrops::weekCounties), so a week is fetched and made once; the line grows as the weeks come in.
void DroughtViewer::loadCropsSeries() {
    if (cropsChart == nullptr) {
        return;
    }
    const int mine = ++cropsSeriesGeneration;
    const auto& list = DroughtCrops::commodities();
    const auto& commodity = list[static_cast<size_t>(std::clamp(comboCropItem.getIndex(), 0, static_cast<int>(list.size()) - 1))];
    int first = comboCropFrom.getIndex(), last = comboCropTo.getIndex();
    if (first < last) {
        std::swap(first, last);
    }
    const auto areas = areaId == "US" ? std::vector<UtilityDrought::Area>{} : selectedAreas();
    const QString place = areaId == "US" ? QString{"the contiguous U.S."} : QString::fromStdString(areas.empty() ? areaId : nameOf(areas));
    const QString title = QString::fromStdString(commodity.name) + " in drought, " + place + " (% of production)";
    {
        const std::lock_guard lock{cropsMutex};
        cropsSeries.clear();
    }
    cropsChart->setProperty("credit", "Sources: U.S. Drought Monitor (National Drought Mitigation Center, USDA, NOAA); USDA NASS Census of Agriculture (2017 for the weeks before July 2024, 2022 after). Calculated by wxqt. " + nassNotice());
    cropsChart->setWeeks({}, title + "  -  reading...");
    struct Prepared {
        std::map<int, DroughtCrops::Table> tables;
        std::set<std::string> inside;
        bool filtered{false};
        std::string error;
    };
    auto prepared = std::make_shared<Prepared>();
    std::vector<QDate> dates;
    for (int back = first; back >= last; back--) {
        dates.push_back(QDate::fromString(QString::fromStdString(mapDate(back)), "yyyyMMdd"));
    }
    const int total = static_cast<int>(dates.size());
    new FutureVoid{this, [prepared, commodity, dates, areas] {
                       const NetManager::Scope background{NetManager::Priority::Background};
                       for (const auto& date : {dates.front(), dates.back()}) {
                           const int census = DroughtCrops::censusFor(date);
                           if (prepared->tables.count(census) == 0) {
                               prepared->tables[census] = DroughtCrops::table(commodity, census, prepared->error);
                           }
                       }
                       if (!areas.empty()) {
                           prepared->inside = DroughtCrops::countiesIn(areas);
                           prepared->filtered = true;
                       }
                   },
                   [this, mine, prepared, commodity, dates, title, total] {
                       if (closed || mine != cropsSeriesGeneration) {
                           return;
                       }
                       if (!prepared->error.empty() && prepared->tables.empty()) {
                           cropsChart->setWeeks({}, QString::fromStdString(prepared->error));
                           return;
                       }
                       const auto done = std::make_shared<std::atomic<int>>(0);
                       const size_t chunk = 6;
                       for (size_t at = 0; at < dates.size(); at += chunk) {
                           const std::vector<QDate> mine6(dates.begin() + static_cast<long>(at), dates.begin() + static_cast<long>(std::min(dates.size(), at + chunk)));
                           new FutureVoid{this, [this, mine, prepared, mine6, done] {
                                              const NetManager::Scope background{NetManager::Priority::Background};
                                              for (const auto& date : mine6) {
                                                  if (mine != cropsSeriesGeneration) {
                                                      return;
                                                  }
                                                  DroughtCrops::WeekCounties week;
                                                  std::string error;
                                                  const auto table = prepared->tables.find(DroughtCrops::censusFor(date));
                                                  if (table != prepared->tables.end() && DroughtCrops::weekCounties(date, week, error)) {
                                                      const auto share = DroughtCrops::share(week, table->second, prepared->filtered ? &prepared->inside : nullptr);
                                                      DroughtChart::Week w;
                                                      w.date = date;
                                                      for (int c = 0; c < 5; c++) {
                                                          w.d[c] = share.atLeast[c];
                                                      }
                                                      const std::lock_guard lock{cropsMutex};
                                                      if (mine == cropsSeriesGeneration) {
                                                          cropsSeries.push_back(w);
                                                      }
                                                  }
                                                  ++*done;
                                              }
                                          },
                                          [this, mine, title, total, done] {
                                              if (closed || mine != cropsSeriesGeneration) {
                                                  return;
                                              }
                                              std::vector<DroughtChart::Week> weeks;
                                              {
                                                  const std::lock_guard lock{cropsMutex};
                                                  weeks = cropsSeries;
                                              }
                                              std::sort(weeks.begin(), weeks.end(), [] (const auto& a, const auto& b) { return a.date < b.date; });
                                              cropsChart->setWeeks(weeks, done->load() < total ? title + "  -  " + QString::number(done->load()) + " of " + QString::number(total) + " weeks read" : title);
                                          }};
                       }
                   }};
}

// The CPC outlooks tab: the area's share in each category of the outlook issued each day over the range chosen. Each day's outlook is read once (the CPC's KMZ, a few hundred KB) and kept as a small grid in
// the drought cache; the shares are counted from the grids for the area chosen above, so a new area needs no fetching.
void DroughtViewer::loadOutlookHistory() {
    if (outlookBars == nullptr) {
        return;
    }
    const int mine = ++outlookHistoryGeneration;
    const auto& kind = DroughtOutlookHistory::kinds()[static_cast<size_t>(std::clamp(comboOutlookKind.getIndex(), 0, 3))];
    static const int rangeDays[8] = {30, 60, 90, 120, 180, 365, 730, 1825};
    const int span = rangeDays[std::clamp(comboOutlookRange.getIndex(), 0, 7)];
    const auto areas = selectedAreas();
    const QString place = areaId == "US" ? QString{"the contiguous U.S."} : QString::fromStdString(areas.empty() ? areaId : nameOf(areas));
    const QDate last = QDate::currentDate().addDays(-1);   // (today's outlook is out in the afternoon: asked for when it is there)
    const QDate first = last.addDays(1 - span);
    const QString title = "Percent of " + place + " in CPC " + QString::fromStdString(kind.name) + " categories, " + first.toString("yyyy-MM-dd") + " to " + last.toString("yyyy-MM-dd");
    {
        const std::lock_guard lock{outlookHistoryMutex};
        outlookHistory.clear();
    }
    outlookBars->setDays({}, title + "  -  reading...", kind.temperature);
    auto mask = std::make_shared<std::vector<uint8_t>>(UtilityDrought::mask(DroughtOutlookHistory::geometry(), areas));
    std::vector<QDate> dates;
    for (QDate d = first; d <= QDate::currentDate(); d = d.addDays(1)) {
        dates.push_back(d);
    }
    const int total = static_cast<int>(dates.size());
    const auto done = std::make_shared<std::atomic<int>>(0);
    const size_t chunk = 8;
    for (size_t at = 0; at < dates.size(); at += chunk) {
        const std::vector<QDate> mine8(dates.begin() + static_cast<long>(at), dates.begin() + static_cast<long>(std::min(dates.size(), at + chunk)));
        new FutureVoid{this, [this, mine, mask, mine8, done, kind] {
                           const NetManager::Scope background{NetManager::Priority::Background};
                           for (const auto& date : mine8) {
                               if (mine != outlookHistoryGeneration) {
                                   return;
                               }
                               UtilityDrought::Raster grid;
                               std::string error;
                               if (DroughtOutlookHistory::day(kind, date, grid, error)) {
                                   OutlookBars::Day d;
                                   d.issued = date;
                                   d.pct = DroughtOutlookHistory::shares(grid, *mask);
                                   const std::lock_guard lock{outlookHistoryMutex};
                                   if (mine == outlookHistoryGeneration) {
                                       outlookHistory.push_back(d);
                                   }
                               }
                               ++*done;
                           }
                       },
                       [this, mine, title, total, done, kind] {
                           if (closed || mine != outlookHistoryGeneration) {
                               return;
                           }
                           std::vector<OutlookBars::Day> days;
                           {
                               const std::lock_guard lock{outlookHistoryMutex};
                               days = outlookHistory;
                           }
                           std::sort(days.begin(), days.end(), [] (const auto& a, const auto& b) { return a.issued < b.issued; });
                           outlookBars->setDays(days, done->load() < total ? title + "  -  " + QString::number(done->load()) + " of " + QString::number(total) + " days read" : title, kind.temperature);
                       }};
    }
}

// The Crops tab: the share of each commodity in each drought category on the week's map and the change of the share of D1 or worse since the week before. The weights are the Census of
// Agriculture's county table (kept in the drought cache; fetched once from Quick Stats with a free key in WXQT_NASS_KEY), the drought is the week's map on the 0.05 degree grid, so no file is
// made for each week and crop. The whole contiguous United States: the area chosen above is not used here yet.
void DroughtViewer::loadCrops() {
    if (cropsTable == nullptr) {
        return;
    }
    const int mine = ++cropsGeneration;
    const auto weeksBack = std::max(0, comboWeek.getIndex());
    const auto date = QDate::fromString(QString::fromStdString(mapDate(weeksBack)), "yyyyMMdd");
    textCrops.setText("Reading the crop areas against the map of " + date.toString("MMMM d, yyyy").toStdString() + "...");
    struct Row {
        QString name, unit;
        DroughtCrops::Share now, before;
        bool haveBefore{false};
        int census{0};
        std::string error;
    };
    auto rows = std::make_shared<std::vector<Row>>();
    const auto areas = areaId == "US" ? std::vector<UtilityDrought::Area>{} : selectedAreas();
    new FutureVoid{this, [rows, date, areas] {
                       const NetManager::Scope background{NetManager::Priority::Ahead};
                       DroughtCrops::WeekCounties now, before;
                       std::string error;
                       const bool haveNow = DroughtCrops::weekCounties(date, now, error);
                       const bool haveBefore = haveNow && DroughtCrops::weekCounties(date.addDays(-7), before, error);
                       const auto inside = areas.empty() ? std::set<std::string>{} : DroughtCrops::countiesIn(areas);
                       const std::set<std::string> * only = areas.empty() ? nullptr : &inside;
                       for (const auto& commodity : DroughtCrops::commodities()) {
                           Row row;
                           row.name = QString::fromStdString(commodity.name);
                           row.unit = QString::fromStdString(commodity.unit);
                           row.census = DroughtCrops::censusFor(date);
                           if (!haveNow) {
                               row.error = error;
                           } else {
                               const auto table = DroughtCrops::table(commodity, row.census, row.error);
                               if (!table.empty()) {
                                   row.now = DroughtCrops::share(now, table, only);
                                   if (haveBefore) {
                                       row.before = DroughtCrops::share(before, DroughtCrops::table(commodity, DroughtCrops::censusFor(date.addDays(-7)), row.error), only);
                                       row.haveBefore = true;
                                   }
                               }
                           }
                           rows->push_back(row);
                       }
                   },
                   [this, rows, mine, date] {
                       if (closed || mine != cropsGeneration) {
                           return;
                       }
                       cropsTable->setRowCount(static_cast<int>(rows->size()));
                       std::string note;
                       for (int r = 0; r < static_cast<int>(rows->size()); r++) {
                           const auto& row = (*rows)[static_cast<size_t>(r)];
                           cropsTable->setItem(r, 0, new QTableWidgetItem{row.name});
                           if (!row.error.empty() && row.now.counties == 0) {
                               note += row.name.toStdString() + ": " + row.error + "  ";
                               for (int c = 1; c < 7; c++) {
                                   cropsTable->setItem(r, c, new QTableWidgetItem{"-"});
                               }
                               continue;
                           }
                           for (int k = 0; k < 5; k++) {
                               cropsTable->setItem(r, k + 1, new QTableWidgetItem{QString::number(row.now.atLeast[k], 'f', 0) + "%"});
                           }
                           if (row.haveBefore) {
                               const double delta = row.now.atLeast[1] - row.before.atLeast[1];
                               const double shown = std::round(delta);
                               auto * item = new QTableWidgetItem{QString{shown > 0 ? "+" : ""} + QString::number(shown, 'f', 0) + " pts" + (shown == 0 ? "" : shown > 0 ? "  \xE2\x96\xB2" : "  \xE2\x96\xBC")};
                               item->setForeground(delta > 0 ? QBrush{QColor{"#c0392b"}} : QBrush{QColor{"#2f7d4b"}});
                               cropsTable->setItem(r, 6, item);
                           } else {
                               cropsTable->setItem(r, 6, new QTableWidgetItem{"-"});
                           }
                       }
                       cropsTable->resizeColumnsToContents();
                       const QString census = QString::number(rows->empty() ? 0 : rows->front().census);
                       const QString credit = "Sources: U.S. Drought Monitor (National Drought Mitigation Center, USDA, NOAA) of " + date.toString("MMMM d, yyyy") + "; USDA NASS " + census +
                                              " Census of Agriculture. Calculated by wxqt. " + nassNotice();
                       cropsTable->setProperty("credit", credit);
                       textCrops.setText("Share of the production in drought on the map of " + date.toString("MMMM d, yyyy").toStdString() + " (" +
                                         (areaId == "US" ? std::string{"the contiguous United States"} : "the counties of " + (selectedAreas().empty() ? areaId : nameOf(selectedAreas()))) +
                                         "). How it is made: Help > Crops in drought.");
                   }};
}

// The area's history file (drought/history/<area>.csv in the data folder): what it lacks is added in the background, a year of months at a time so that a stop loses little, and the
// chart is redrawn as it grows. The weather columns go back to January 2017 (where the CPC's rank files begin); the drought shares are taken from the Monitor map of the last Tuesday of each
// of the last 36 months.
void DroughtViewer::updateHistory() {
    if (states->empty()) {
        return;
    }
    const int mine = ++historyGeneration;
    const auto areas = selectedAreas();
    const bool country = areaId == "US";
    const std::string id = areaId;
    const std::string name = country ? "Contiguous United States" : (areas.empty() ? id : nameOf(areas));
    const auto box = boxFor(areas, country, 0.04, 260);
    history = DroughtHistory::read(id);
    showHistory();
    // the Drought Monitor's own weekly statistics, for the kinds of area it keeps them for (the country, a state, a county, a forecast office): the whole record in one request
    std::string route, aoi;
    const auto digits = [] (const std::string& s) { return !s.empty() && std::all_of(s.begin(), s.end(), [] (unsigned char ch) { return std::isdigit(ch); }); };
    if (country) {
        route = "USStatistics";
        aoi = "conus";
    } else if (id.size() == 2 && digits(id)) {
        route = "StateStatistics";
        aoi = id;
    } else if (id.size() == 5 && digits(id)) {
        route = "CountyStatistics";
        aoi = id;
    } else if (std::any_of(offices->begin(), offices->end(), [&id] (const auto& o) { return o.id == id; })) {
        route = "WeatherForecastOfficeStatistics";
        aoi = id;
    }
    const QPointer<DroughtViewer> self{this};   // (the worker calls back through postToGui: this screen may be gone by then)
    new FutureVoid{this, [self, id, name, areas, box, mine, route, aoi] {
                       const NetManager::Scope background{NetManager::Priority::Background};
                       UtilityDrought::Raster like;
                       like.west = box.west;
                       like.north = box.north;
                       like.step = box.step;
                       like.columns = std::max(1, static_cast<int>(std::ceil((box.east - box.west) / box.step)));
                       like.rows = std::max(1, static_cast<int>(std::ceil((box.north - box.south) / box.step)));
                       const auto mask = UtilityDrought::mask(like, areas);
                       const std::string root = "https://ftp.cpc.ncep.noaa.gov/GIS/USDM_Products/";
                       auto rows = DroughtHistory::read(id);
                       std::map<QString, size_t> at;
                       for (size_t i = 0; i < rows.size(); i++) {
                           at[rows[i].month] = i;
                       }
                       const auto today = QDate::currentDate();
                       const auto lastMonth = QDate{today.year(), today.month(), 1}.addMonths(-1);
                       int sinceSave = 0;
                       const auto save = [&] {
                           std::sort(rows.begin(), rows.end(), [] (const auto& a, const auto& b) { return a.month < b.month; });
                           DroughtHistory::write(id, name, rows);
                           sinceSave = 0;
                           postToGui(self, [self, mine, id] {
                               if (!self->closed && mine == self->historyGeneration) {
                                   self->history = DroughtHistory::read(id);
                                   self->showHistory();
                               }
                           });
                       };
                       bool haveWeeks = false;
                       if (!route.empty()) {   // the weekly statistics since 2000: only what is newer than the file is asked for
                           auto weeks = DroughtHistory::readWeeks(id);
                           const QDate from = weeks.empty() ? QDate{2000, 1, 1} : QDate::fromString(weeks.back().date, "yyyyMMdd").addDays(-21);
                           const std::string url = "https://usdmdataservices.unl.edu/api/" + route + "/GetDroughtSeverityStatisticsByAreaPercent?aoi=" + aoi + "&startdate=" + from.toString("M/d/yyyy").toStdString() +
                               "&enddate=" + today.toString("M/d/yyyy").toStdString() + "&statisticsType=1";
                           const auto fresh = DroughtHistory::parseWeeks(URL::getBytes(url).toStdString());
                           if (!fresh.empty()) {
                               std::map<QString, DroughtHistory::Week> byDate;
                               for (const auto& w : weeks) {
                                   byDate[w.date] = w;
                               }
                               for (const auto& w : fresh) {
                                   byDate[w.date] = w;   // a newer number for a week replaces the old one
                               }
                               weeks.clear();
                               for (const auto& [date, w] : byDate) {
                                   weeks.push_back(w);
                               }
                               DroughtHistory::writeWeeks(id, name, weeks);
                           }
                           if (!weeks.empty()) {
                               haveWeeks = true;
                               DroughtHistory::fillMonths(rows, weeks);
                               at.clear();
                               for (size_t i = 0; i < rows.size(); i++) {
                                   at[rows[i].month] = i;
                               }
                               save();
                           }
                       }
                       for (auto month = lastMonth; month >= QDate{2017, 1, 1}; month = month.addMonths(-1)) {   // the newest first, so the recent years show soonest
                           if (!self || self->closed || mine != self->historyGeneration) {
                               return;
                           }
                           const auto key = month.toString("yyyyMM").toStdString();
                           const auto label = month.toString("yyyy-MM");
                           if (!at.count(label)) {
                               DroughtHistory::Row r;
                               r.month = label;
                               at[label] = rows.size();
                               rows.push_back(r);
                           }
                           auto& r = rows[at[label]];
                           bool changed = false;
                           if (!r.hasWeather()) {
                               const double total = UtilityDrought::meanOver(precipField("p.full." + key + ".tif", root + "precip/total/monthly/p.full." + key + ".tif"), like, mask);
                               const double anomaly = UtilityDrought::meanOver(precipField("p.anom." + key + ".tif", root + "precip/anom/monthly/p.anom." + key + ".tif"), like, mask);
                               const double rank = UtilityDrought::meanOver(precipField("p.rank." + key + ".tif", root + "precip/percentile/monthly/p.rank." + key + ".tif"), like, mask);
                               const double warm = UtilityDrought::meanOver(precipField("t.anom." + key + ".tif", root + "temp/anom/monthly/t.anom." + key + ".tif"), like, mask);
                               const double warmRank = UtilityDrought::meanOver(precipField("t.rank." + key + ".tif", root + "temp/percentile/monthly/t.rank." + key + ".tif"), like, mask);
                               if (!std::isnan(total) && !std::isnan(anomaly)) {
                                   r.rain = std::max(0.0, total);
                                   r.departure = anomaly;
                                   r.normal = r.rain - anomaly;
                                   r.percent = r.normal > 1.0 ? r.rain / r.normal * 100.0 : NAN;
                                   r.rainRank = std::isnan(rank) ? NAN : std::clamp(rank, 0.0, 100.0);
                                   r.temperature = warm;
                                   r.temperatureRank = std::isnan(warmRank) ? NAN : std::clamp(warmRank, 0.0, 100.0);
                                   changed = true;
                               }
                           }
                           if (!haveWeeks && !r.hasDrought() && month >= lastMonth.addMonths(-35)) {   // the last 36 months: the map of the last Tuesday of the month
                               auto tuesday = month.addMonths(1).addDays(-1);
                               while (tuesday.dayOfWeek() != 2) {
                                   tuesday = tuesday.addDays(-1);
                               }
                               UtilityDrought::Monitor monitor;
                               std::string error;
                               if (loadMonitor(tuesday.toString("yyyyMMdd").toStdString(), monitor, error)) {
                                   const auto raster = UtilityDrought::rasterize(monitor, like.west, box.south, box.east, box.north, box.step);
                                   const auto share = UtilityDrought::share(raster, mask);
                                   r.mapDate = tuesday.toString("yyyyMMdd");
                                   for (int k = 0; k < 5; k++) {
                                       r.d[k] = share.atLeast[k];
                                   }
                                   r.dsci = share.dsci();
                                   changed = true;
                               }
                           }
                           if (changed && ++sinceSave >= 6) {
                               save();
                           }
                       }
                       if (sinceSave > 0) {
                           save();
                       }
                   },
                   [this, mine] {
                       if (closed || mine != historyGeneration) {
                           return;
                       }
                       history = DroughtHistory::read(areaId);
                       showHistory();
                   }};
}

void DroughtViewer::showHistory() {
    const int column = std::clamp(comboHistory.getIndex(), 0, 6);
    const bool inches = UIPreferences::unitsF;
    std::vector<HistoryChart::Point> points;
    for (const auto& r : history) {
        HistoryChart::Point p;
        p.month = r.month;
        double v = NAN;
        switch (column) {
            case 0: v = r.departure * (inches ? 1.0 / 25.4 : 1.0); break;
            case 1: v = r.percent; break;
            case 2: v = r.rainRank; break;
            case 3: v = r.temperature * (inches ? 1.8 : 1.0); break;
            case 4: v = r.temperatureRank; break;
            case 5: v = r.d[1]; break;
            default: v = r.dsci; break;
        }
        p.ok = !std::isnan(v);
        p.value = p.ok ? v : 0.0;
        points.push_back(p);
    }
    while (!points.empty() && !points.front().ok) {   // the years before the column begins
        points.erase(points.begin());
    }
    const QString units[] = {inches ? "in" : "mm", "%", "rank", inches ? "F" : "C", "rank", "%", "index"};
    const bool bars = column == 0 || column == 3;
    const double reference = column == 1 ? 100.0 : (column == 2 || column == 4) ? 50.0 : std::nan("");
    const QString label = areaId == "US" ? "the contiguous U.S." : QString::fromStdString(selectedAreas().empty() ? areaId : nameOf(selectedAreas()));
    historyChart->setSeries(points, comboHistory.getValue().c_str() + QString{" - "} + label, units[column], bars, reference, column == 3, (column == 2 || column == 4) ? 0.0 : 0.0, (column == 2 || column == 4) ? 100.0 : 0.0);
    int weather = 0, drought = 0;
    for (const auto& r : history) {
        weather += r.hasWeather();
        drought += r.hasDrought();
    }
    textHistory.setText((QString::number(history.size()) + " months in the history of " + label + " (" + QString::number(weather) + " with rain and temperature, " + QString::number(drought) +
                         " with drought shares); more are added in the background.  File: " + DroughtHistory::fileFor(areaId)).toStdString());
}

void DroughtViewer::exportHistory() {
    const auto source = DroughtHistory::fileFor(areaId);
    if (!QFile::exists(source)) {
        QMessageBox::information(this, "Export", "The history of this area is still being built: try again in a moment.");
        return;
    }
    const auto target = ChartExport::askSave(this, "Export the history", "drought history " + QString::fromStdString(areaId), "csv", "CSV files (*.csv)");
    if (target.isEmpty()) {
        return;
    }
    QFile::remove(target);
    if (!QFile::copy(source, target)) {
        QMessageBox::warning(this, "Export", "The file could not be written.");
    }
}

// the picture arrives; the status line says what it is
void DroughtViewer::showPicture(ZoomImage * target, Text * status, const std::string& url, const std::string& what, int * generation) {
    const int mine = ++(*generation);
    status->setText("Loading " + what + "...");
    new FutureBytes{this, url, [this, target, status, what, generation, mine] (const QByteArray& bytes) {
        if (closed || mine != *generation) {
            return;
        }
        if (bytes.size() < 2000 || bytes.startsWith("<")) {
            status->setText(what + " is not available right now.");
            return;
        }
        target->hasImage() ? target->setBytesKeepView(bytes) : target->setBytes(bytes);
        status->setText(what);
    }};
}

// The Normals tab's map: the stations' departure from the 1991-2020 normal (temperature, rain) over the last days or the month, carried to a grid as the master map's climate layer does
// (climate/GridAnalysis), drawn like the Monitor's map: sharp at any zoom, the borders, the chosen area outlined, the value under the pointer.
void DroughtViewer::loadPrecip() {
    static const int periodDays[] = {7, 14, 30, 60, 90, 0, -1, 183, 274, 365};   // > 0: the last this many days; 0: the month so far; -1: last month
    static const char * measures[] = {"avgt-dep", "maxt-dep", "mint-dep", "pcpn-dep", "pcpn-pct"};
    if (precipMap == nullptr) {
        return;
    }
    if (comboKind.getIndex() == 5) {
        loadRainTotal();
        return;
    }
    const auto * product = AcisClimate::product(measures[std::clamp(comboKind.getIndex(), 0, 4)]);
    if (product == nullptr) {
        return;
    }
    const int days = periodDays[std::clamp(comboPeriod.getIndex(), 0, 9)];
    const QDate end = QDate::currentDate().addDays(-1);
    QDate from, to;
    if (days > 0) {
        to = end;
        from = end.addDays(-(days - 1));
    } else if (days == 0) {
        to = end;
        from = QDate{end.year(), end.month(), 1};
    } else {
        to = QDate{end.year(), end.month(), 1}.addDays(-1);
        from = QDate{to.year(), to.month(), 1};
    }
    // the rain departure's bands are a month's: a longer period's departure is that many times larger, so the bands are too
    const double bandScale = product->id == "pcpn-dep" && days > 30 ? std::min(12.0, days / 30.0) : 1.0;
    const int mine = ++precipGeneration;
    textPrecip.setText(std::string{"Reading the stations of the Regional Climate Centers' ACIS for "} + from.toString("MMM d").toStdString() + " to " + to.toString("MMM d").toStdString() + " ...");
    struct Loaded {
        std::shared_ptr<DroughtMap::FieldLayer> layer;
        std::string error;
        int stations{0};
    };
    auto result = std::make_shared<Loaded>();
    precipLoading = true;
    tickPrecip(mine, [from, to] { return "Reading the stations of the Regional Climate Centers' ACIS for " + from.toString("MMM d").toStdString() + " to " + to.toString("MMM d").toStdString() + ": " + AcisClimate::progressText(); });
    new FutureVoid{this, [product, from, to, result, bandScale] {
                       const NetManager::Scope background{NetManager::Priority::Ahead};
                       const auto& region = AcisClimate::regions().front();   // the contiguous United States
                       const auto read = AcisClimate::read(*product, region, from, to);
                       result->error = read.error;
                       result->stations = static_cast<int>(read.stations.size());
                       if (read.stations.empty()) {
                           return;
                       }
                       std::vector<GridAnalysis::Point> points;
                       points.reserve(read.stations.size());
                       for (const auto& s : read.stations) {
                           points.push_back({s.lat, s.lon, s.value});
                       }
                       GridAnalysis::Spec spec;
                       spec.west = region.west;
                       spec.south = region.south;
                       spec.east = region.east;
                       spec.north = region.north;
                       spec.step = region.step;
                       spec.reachKm = region.reachKm;
                       spec.fillGapsKm = region.nearestKm * 1.7;
                       spec.baseKm = region.reachKm * 0.35;
                       spec.nearestKm = region.nearestKm;
                       const auto field = GridAnalysis::analyze(points, spec);
                       auto layer = std::make_shared<DroughtMap::FieldLayer>();
                       layer->west = region.west;
                       layer->north = region.north;
                       layer->step = region.step;
                       layer->columns = field.columns;
                       layer->rows = field.rows;
                       layer->values = field.values;
                       layer->unit = product->unit;
                       layer->decimals = product->decimals;
                       layer->image = QImage{field.columns, field.rows, QImage::Format_ARGB32_Premultiplied};
                       layer->image.fill(Qt::transparent);
                       for (int row = 0; row < field.rows; row++) {
                           auto * line = reinterpret_cast<QRgb *>(layer->image.scanLine(row));
                           for (int column = 0; column < field.columns; column++) {
                               const float v = field.values[static_cast<size_t>(row) * static_cast<size_t>(field.columns) + static_cast<size_t>(column)];
                               if (!std::isnan(v)) {
                                   const QColor c = product->bands[static_cast<size_t>(AcisClimate::bandOf(*product, v / bandScale))].color;
                                   line[column] = qPremultiply(qRgba(c.red(), c.green(), c.blue(), 255));
                               }
                           }
                       }
                       const auto& bands = product->bands;
                       const auto edge = [bandScale, product] (const QString& label) { return bandScale == 1.0 ? label : QString::number(label.toDouble() * bandScale, 'f', 0); };
                       for (size_t i = bands.size(); i > 0; i--) {   // the key, the highest band first: "9 and over", "7 to 9", ... "under -9"
                           const auto& band = bands[i - 1];
                           QString text;
                           if (i == bands.size()) {
                               text = edge(band.label) + " and over";
                           } else if (i == 1) {
                               text = "under " + edge(bands[1].label);
                           } else {
                               text = edge(band.label) + " to " + edge(bands[i].label);
                           }
                           layer->key.emplace_back(band.color, text + " " + product->unit);
                       }
                       result->layer = layer;
                   },
                   [this, result, mine, product, from, to] {
                       if (closed || mine != precipGeneration) {
                           return;
                       }
                       precipLoading = false;
                       if (!result->layer) {
                           textPrecip.setText("No station data came back" + (result->error.empty() ? std::string{"."} : ": " + result->error));
                           precipMap->setField(nullptr);
                           return;
                       }
                       precipMap->setField(result->layer);
                       precipMap->setCaption(product->label + "\n" + from.toString(from.daysTo(to) > 150 ? "MMM d, yyyy" : "MMM d") + " to " + to.toString("MMM d, yyyy"));
                       textPrecip.setText(std::string{"Stations of the Regional Climate Centers (ACIS) against the 1991-2020 normals, "} + std::to_string(result->stations) + " stations, carried to a grid. Wheel to zoom, drag to move, double click to fit the area.");
                   }};
}

// The rain that fell (NOAA's MRMS multi-sensor totals added up over the period, DroughtRain) on the Normals tab's map: the contiguous United States and the populated strip of Canada, in inches or
// millimeters as the person's units say; the bands grow with the length of the period.
void DroughtViewer::loadRainTotal() {
    static const int periodDays[] = {7, 14, 30, 60, 90, 0, -1, 183, 274, 365};   // as loadPrecip: > 0 the last days, 0 the month so far, -1 last month
    static const double bandScale[] = {1.0, 1.7, 3.0, 5.0, 7.0, 3.0, 3.0, 1.0, 1.5, 2.0};   // (the last three: the long table below)   // the inches of the first band's step for a week, taken to the period
    const int choice = std::clamp(comboPeriod.getIndex(), 0, 9);
    QDateTime end = DroughtRain::latestEnd();
    int days = periodDays[choice];
    if (days == 0) {
        days = end.date().day();   // the days of this month so far (the totals end at 12 UTC)
    } else if (days < 0) {
        const QDate first{end.date().year(), end.date().month(), 1};
        end = QDateTime{first, QTime{12, 0}, QTimeZone::utc()};
        days = first.addMonths(-1).daysInMonth();
    }
    const int mine = ++precipGeneration;
    const bool inches = UIPreferences::unitsF;
    const double scale = bandScale[choice];
    const QDateTime from = end.addDays(-days);
    textPrecip.setText("Adding up NOAA's MRMS rain totals for " + from.toString("MMM d").toStdString() + " to " + end.toString("MMM d").toStdString() + " (the first time a day is read it is downloaded, about 4 MB) ...");
    struct Loaded {
        std::shared_ptr<DroughtMap::FieldLayer> layer;
        std::string error;
        int files{0};
    };
    auto result = std::make_shared<Loaded>();
    const bool longPeriod = choice >= 7;
    auto done = std::make_shared<std::atomic<int>>(0);
    const int total = DroughtRain::pieces(days);
    precipLoading = true;
    tickPrecip(mine, [done, total, from, end] {
        return "Adding up NOAA's MRMS rain totals for " + from.toString("MMM d").toStdString() + " to " + end.toString("MMM d").toStdString() + ": " + std::to_string(done->load()) + " of " + std::to_string(total) +
               " files read (a day not read before is downloaded, about 4 MB; it is kept after that) ...";
    });
    new FutureVoid{this, [result, end, days, inches, scale, longPeriod, done] {
                       const NetManager::Scope background{NetManager::Priority::Ahead};
                       const auto grid = DroughtRain::total(end, days, done.get());
                       result->error = grid.error;
                       result->files = grid.files;
                       if (grid.empty()) {
                           return;
                       }
                       struct Band {
                           double inch;
                           const char * color;
                       };
                       static const Band shortBands[] = {{0.01, "#c9efc4"}, {0.25, "#7fd68a"}, {0.5, "#2fb34a"}, {1.0, "#35b6e6"}, {2.0, "#1f78d1"}, {3.0, "#4a3fc4"}, {4.0, "#8a3fc4"}, {6.0, "#c43fa8"},
                                                         {8.0, "#e8344f"}, {12.0, "#9b1010"}};
                       static const Band longBands[] = {{0.01, "#c9efc4"}, {2.0, "#7fd68a"}, {5.0, "#2fb34a"}, {10.0, "#35b6e6"}, {15.0, "#1f78d1"}, {20.0, "#4a3fc4"}, {30.0, "#8a3fc4"}, {40.0, "#c43fa8"},
                                                        {60.0, "#e8344f"}, {80.0, "#9b1010"}};   // a half year to a year
                       const Band * bands = longPeriod ? longBands : shortBands;
                       const int count = 10;
                       std::vector<double> edges;   // in the person's unit
                       for (int i = 0; i < 10; i++) {
                           edges.push_back(bands[i].inch * (bands[i].inch < 0.02 ? 1.0 : scale) * (inches ? 1.0 : 25.4));
                       }
                       auto layer = std::make_shared<DroughtMap::FieldLayer>();
                       layer->west = grid.west;
                       layer->north = grid.north;
                       layer->step = grid.step;
                       layer->columns = grid.columns;
                       layer->rows = grid.rows;
                       layer->unit = inches ? "in" : "mm";
                       layer->decimals = inches ? 2 : 0;
                       layer->values.resize(grid.mm.size());
                       layer->image = QImage{grid.columns, grid.rows, QImage::Format_ARGB32_Premultiplied};
                       layer->image.fill(Qt::transparent);
                       for (int row = 0; row < grid.rows; row++) {
                           auto * line = reinterpret_cast<QRgb *>(layer->image.scanLine(row));
                           for (int column = 0; column < grid.columns; column++) {
                               const size_t at = static_cast<size_t>(row) * static_cast<size_t>(grid.columns) + static_cast<size_t>(column);
                               const float v = std::isnan(grid.mm[at]) ? grid.mm[at] : static_cast<float>(grid.mm[at] / (inches ? 25.4 : 1.0));
                               layer->values[at] = v;
                               if (std::isnan(v)) {
                                   continue;
                               }
                               int band = -1;
                               for (int i = 0; i < count; i++) {
                                   if (v >= edges[static_cast<size_t>(i)]) {
                                       band = i;
                                   }
                               }
                               if (band >= 0) {
                                   const QColor c{bands[band].color};
                                   line[column] = qPremultiply(qRgba(c.red(), c.green(), c.blue(), 235));
                               }
                           }
                       }
                       for (int i = count - 1; i >= 0; i--) {
                           const double e = edges[static_cast<size_t>(i)];
                           layer->key.emplace_back(QColor{bands[i].color}, (i == count - 1 ? QString{"%1 and over "} : i == 0 ? QString{"%1 to %2 "} : QString{"%1 to %2 "}).arg(e, 0, 'f', inches ? 2 : 0).arg(i == count - 1 ? 0.0 : edges[static_cast<size_t>(i) + 1], 0, 'f', inches ? 2 : 0) + layer->unit);
                       }
                       result->layer = layer;
                   },
                   [this, result, mine, from, end, inches] {
                       if (closed || mine != precipGeneration) {
                           return;
                       }
                       precipLoading = false;
                       if (!result->layer) {
                           textPrecip.setText("No MRMS rain came back" + (result->error.empty() ? std::string{"."} : ": " + result->error));
                           precipMap->setField(nullptr);
                           return;
                       }
                       precipMap->setField(result->layer);
                       precipMap->setCaption(QString{"Rain total (%1)\n%2 to %3, 12 UTC to 12 UTC"}.arg(inches ? "inches" : "mm").arg(from.toString(from.daysTo(end) > 150 ? "MMM d, yyyy" : "MMM d")).arg(end.toString("MMM d, yyyy")));
                       textPrecip.setText("NOAA's MRMS multi-sensor rain (radar corrected by gauges), " + std::to_string(result->files) + " files added up. Over Canada mostly radar: it says where it rained, less sure how much. Wheel to zoom, drag to move, double click to fit the area.");
                   }};
}

void DroughtViewer::tickPrecip(int generation, const std::function<std::string()>& text) {
    // the label's own text, not Text::setText (it adjusts the label's size to the new words, and a line set again and again shrinks to a narrow column)
    const auto show = [this, text] {
        if (auto * label = textPrecip.getView()) {
            label->setText(QString::fromStdString(text()));
        }
    };
    show();
    auto * timer = new QTimer{this};
    QObject::connect(timer, &QTimer::timeout, this, [this, timer, generation, show] {
        if (closed || generation != precipGeneration || !precipLoading) {   // a newer reading started, or this one is done: its own line takes over
            timer->deleteLater();
            return;
        }
        show();
    });
    timer->start(500);
}

void DroughtViewer::loadOutlook() {
    const int i = std::clamp(comboOutlook.getIndex(), 0, static_cast<int>(outlooks.size()) - 1);
    const auto& entry = outlooks[static_cast<size_t>(i)];
    const bool zones = !entry.zones.empty() && soilMap != nullptr;
    const bool grid = (!entry.grid.empty() || zones) && soilMap != nullptr;
    outlookImage.setVisible(!grid);
    if (soilMap != nullptr) {
        soilMap->setVisible(grid);
        if (!zones) {
            soilMap->setZones({});
        }
        if (!zones && !grid) {
            soilMap->setField(nullptr);
        }
    }
    if (zones) {
        loadOutlookZones(entry.zones, entry.label);
        return;
    }
    if (grid) {
        loadSoil(entry.grid, entry.label);
        return;
    }
    ++soilGeneration;   // a grid still on its way is no longer wanted
    showPicture(&outlookImage, &textOutlook, entry.url, entry.label + ".  NOAA Climate Prediction Center.", &outlookGeneration);
}

// The CPC's drought outlook (the month's or the season's, issued on the last day of each month) as named areas on the zoomable map: the zip of its polygons (17 MB, kept for good under its issue
// date), the KMZ inside it. Persistence is brown, improvement tan, removal green, development yellow; where nothing is drawn there is no drought now and none expected.
void DroughtViewer::loadOutlookZones(const std::string& kind, const std::string& label) {
    const int mine = ++soilGeneration;
    soilMap->setField(nullptr);
    textOutlook.setText("Reading " + label + " ...");
    struct Loaded {
        std::shared_ptr<UtilityDrought::Outlook> outlook;
        std::string error;
    };
    auto result = std::make_shared<Loaded>();
    new FutureVoid{this, [kind, result] {
                       const NetManager::Scope background{NetManager::Priority::Visible};
                       const PermanentCache store{"drought"};
                       const auto today = QDate::currentDate();
                       // the files the CPC posts: the monthly outlook on the last day of each month; the seasonal one on the third Thursday and updated on the last day (sdo_update_...)
                       std::vector<std::pair<QDate, std::string>> files;
                       for (int back = 0; back < 3; back++) {
                           const QDate first = QDate{today.year(), today.month(), 1}.addMonths(-back);
                           files.emplace_back(QDate{first.year(), first.month(), first.daysInMonth()}, (kind == "sdo" ? "sdo_update_polygons_" : "mdo_polygons_") + QDate{first.year(), first.month(), first.daysInMonth()}.toString("yyyyMMdd").toStdString());
                           if (kind == "sdo") {
                               QDate thursday = first;
                               while (thursday.dayOfWeek() != 4) {
                                   thursday = thursday.addDays(1);
                               }
                               thursday = thursday.addDays(14);
                               files.emplace_back(thursday, "sdo_polygons_" + thursday.toString("yyyyMMdd").toStdString());
                           }
                       }
                       std::sort(files.begin(), files.end(), [] (const auto& x, const auto& y) { return x.first > y.first; });
                       for (const auto& [issue, base] : files) {
                           if (issue > today) {
                               continue;
                           }
                           const auto name = base + ".zip";
                           const auto got = store.fetch(name, name, 1000000, [&name] { return URL::getBytes("https://ftp.cpc.ncep.noaa.gov/GIS/droughtlook/" + name).toStdString(); });
                           if (got.text.empty()) {
                               continue;
                           }
                           auto outlook = std::make_shared<UtilityDrought::Outlook>();
                           if (UtilityDrought::parseOutlookZip(got.text, *outlook, result->error)) {
                               result->outlook = outlook;
                               return;
                           }
                       }
                       if (result->error.empty()) {
                           result->error = "the outlook's file could not be downloaded";
                       }
                   },
                   [this, result, mine, label] {
                       if (closed || mine != soilGeneration) {
                           return;
                       }
                       if (!result->outlook) {
                           textOutlook.setText("No outlook came back: " + result->error);
                           soilMap->setZones({});
                           soilMap->setCaption("");
                           return;
                       }
                       struct Style {
                           const char * name, * words, * color;
                       };
                       static const Style styles[] = {{"Persistence", "drought persists", "#a0724c"}, {"Improvement", "drought remains but improves", "#e6cd9a"}, {"Removal", "drought removal", "#7fbf6a"},
                                                      {"Development", "drought development", "#f0e442"}, {"Worsens", "drought worsens", "#e08a2b"}};
                       std::vector<DroughtMap::Zone> zones;
                       for (const auto& style : styles) {
                           for (const auto& z : result->outlook->zones) {
                               if (z.name == style.name) {
                                   zones.push_back({QString{style.words}, QColor{style.color}, z.shapes});
                               }
                           }
                       }
                       soilMap->setZones(std::move(zones));
                       soilMap->setCaption(QString::fromStdString(result->outlook->title.empty() ? label : result->outlook->title));
                       textOutlook.setText(std::string{"NOAA Climate Prediction Center, drawn from its polygons: brown where drought persists, tan where it remains but improves, green where it is removed, yellow where it develops. "
                                                       "No colour: no drought now or expected. Wheel to zoom, drag to move, double click to fit the area."});
                   }};
}

// CPC's soil moisture percentile (the ensemble of the NLDAS land models, 1/8 degree over the contiguous United States, a few days behind) as a field layer: where the soil is among the same
// days of 1979 to now, in the picture's bands (under 2 the driest, 30 to 70 the middle, over 98 the wettest).
void DroughtViewer::loadSoil(const std::string& url, const std::string& label) {
    const int mine = ++soilGeneration;
    textOutlook.setText("Reading " + label + " ...");
    struct Loaded {
        std::shared_ptr<DroughtMap::FieldLayer> layer;
        std::string error, valid;
    };
    auto result = std::make_shared<Loaded>();
    const bool eddi = url.rfind("eddi:", 0) == 0;   // "eddi:<zip url>|<file in it>": the CPC's evaporative demand index, a zip of GeoTIFFs
    new FutureVoid{this, [url, result, eddi] {
                       const NetManager::Scope background{NetManager::Priority::Visible};
                       std::string bytes;
                       if (eddi) {
                           const auto bar = url.find('|');
                           const auto zip = URL::getBytes(url.substr(5, bar - 5)).toStdString();
                           std::map<std::string, std::string> files;
                           UtilityZip::read(zip, files);
                           const auto found = files.find(url.substr(bar + 1));
                           bytes = found == files.end() ? std::string{} : found->second;
                       } else {
                           bytes = URL::getBytes(url).toStdString();
                       }
                       const auto bin = UtilityGrib::gdalBinDir();
                       if (bytes.size() < 1000 || bin.empty()) {
                           result->error = bytes.size() < 1000 ? "the grid could not be downloaded" : "GDAL not found";
                           return;
                       }
                       QTemporaryFile tif{QDir::tempPath() + "/wxqt_soil_XXXXXX.tif"};
                       if (!tif.open()) {
                           return;
                       }
                       tif.write(bytes.data(), static_cast<qint64>(bytes.size()));
                       tif.flush();
                       const QString raw = tif.fileName() + ".raw";
                       QProcess translate;
                       translate.start(QString::fromStdString(bin) + "/gdal_translate", {"-q", "-of", "ENVI", "-ot", "Float32", tif.fileName(), raw});
                       translate.waitForFinished(60000);
                       QProcess info;
                       info.start(QString::fromStdString(bin) + "/gdalinfo", {"-mdd", "all", tif.fileName()});
                       info.waitForFinished(30000);
                       const auto infoText = QString::fromUtf8(info.readAllStandardOutput());
                       const auto date = QRegularExpression{"VALID_DATE=(\\d{8})"}.match(infoText);
                       if (date.hasMatch()) {
                           result->valid = date.captured(1).toStdString();
                       }
                       const auto validTime = QRegularExpression{"ValidTime=(\\d{4})-(\\d{2})-(\\d{2})"}.match(infoText);
                       if (validTime.hasMatch()) {
                           result->valid = (validTime.captured(1) + validTime.captured(2) + validTime.captured(3)).toStdString();
                       }
                       QFile data{raw}, header{raw.left(raw.size() - 4) + ".hdr"};
                       const auto cells = data.open(QIODevice::ReadOnly) ? data.readAll() : QByteArray{};
                       const auto hdr = header.open(QIODevice::ReadOnly) ? QString::fromUtf8(header.readAll()) : QString{};
                       QFile::remove(raw);
                       QFile::remove(raw + ".aux.xml");
                       QFile::remove(raw.left(raw.size() - 4) + ".hdr");
                       const auto number = [&hdr] (const char * key) {
                           const auto m = QRegularExpression{QString{"\\b%1\\s*=\\s*([-0-9.]+)"}.arg(key)}.match(hdr);
                           return m.hasMatch() ? m.captured(1).toInt() : -1;
                       };
                       const auto info2 = QRegularExpression{"map info = \\{[^,]*,\\s*1(?:\\.0+)?,\\s*1(?:\\.0+)?,\\s*([-0-9.]+),\\s*([-0-9.]+),\\s*([-0-9.]+),\\s*([-0-9.]+)"}.match(hdr);
                       const int columns = number("samples"), rows = number("lines");
                       if (columns < 2 || rows < 2 || !info2.hasMatch() || cells.size() != static_cast<qsizetype>(columns) * rows * 4) {
                           result->error = "the grid is not on a plain latitude / longitude grid";
                           return;
                       }
                       std::vector<float> values(static_cast<size_t>(columns) * static_cast<size_t>(rows));
                       std::memcpy(values.data(), cells.constData(), static_cast<size_t>(cells.size()));
                       if (QRegularExpression{"byte order\\s*=\\s*1"}.match(hdr).hasMatch()) {
                           for (auto& v : values) {
                               unsigned char b[4];
                               std::memcpy(b, &v, 4);
                               std::swap(b[0], b[3]);
                               std::swap(b[1], b[2]);
                               std::memcpy(&v, b, 4);
                           }
                       }
                       for (auto& v : values) {
                           if (eddi ? (v < -20.0f || v > 20.0f) : (v < -1.0f || v > 100.5f)) {   // -999 (or the huge no-data number): no value
                               v = std::nanf("");
                           }
                       }
                       struct Band {
                           float from;
                           const char * color;
                           const char * text;
                       };
                       static const Band eddiBands[] = {{-99.0f, "#0b3d91", "-2 and under (wet: low demand)"}, {-2.0f, "#2166ac", "-2 to -1.5"}, {-1.5f, "#4393c3", "-1.5 to -1"}, {-1.0f, "#92c5de", "-1 to -0.5"},
                                                        {-0.5f, "#ffffff", "-0.5 to 0.5 (normal)"}, {0.5f, "#ffe27a", "0.5 to 1"}, {1.0f, "#fdb63f", "1 to 1.5"}, {1.5f, "#ff6a00", "1.5 to 2"},
                                                        {2.0f, "#a50000", "2 and over (dry: high demand)"}};
                       static const Band bands[] = {{0.0f, "#a50000", "under 2"}, {2.0f, "#e31a1c", "2 to 5"}, {5.0f, "#ff6a00", "5 to 10"}, {10.0f, "#fdb63f", "10 to 20"}, {20.0f, "#ffe27a", "20 to 30"},
                                                    {30.0f, "#ffffff", "30 to 70 (middle)"}, {70.0f, "#dff5d8", "70 to 80"}, {80.0f, "#b2f0a0", "80 to 90"}, {90.0f, "#6fdc6f", "90 to 95"},
                                                    {95.0f, "#3cb94b", "95 to 98"}, {98.0f, "#14962b", "98 and over"}};
                       const Band * table = eddi ? eddiBands : bands;
                       const int count = eddi ? 9 : 11;
                       const float clearFrom = eddi ? -0.5f : 30.0f, clearTo = eddi ? 0.5f : 70.0f;
                       auto layer = std::make_shared<DroughtMap::FieldLayer>();
                       layer->west = info2.captured(1).toDouble();
                       layer->north = info2.captured(2).toDouble();
                       layer->step = info2.captured(3).toDouble();
                       layer->columns = columns;
                       layer->rows = rows;
                       layer->values = values;
                       layer->unit = eddi ? "EDDI" : "percentile";
                       layer->decimals = eddi ? 2 : 0;
                       layer->image = QImage{columns, rows, QImage::Format_ARGB32_Premultiplied};
                       layer->image.fill(Qt::transparent);
                       for (int row = 0; row < rows; row++) {
                           auto * line = reinterpret_cast<QRgb *>(layer->image.scanLine(row));
                           for (int column = 0; column < columns; column++) {
                               const float v = values[static_cast<size_t>(row) * static_cast<size_t>(columns) + static_cast<size_t>(column)];
                               if (std::isnan(v) || (v >= clearFrom && v < clearTo)) {   // the middle is left clear, so the land shows through
                                   continue;
                               }
                               int band = 0;
                               for (int k = 0; k < count; k++) {
                                   if (v >= table[k].from) {
                                       band = k;
                                   }
                               }
                               const QColor c{table[band].color};
                               line[column] = qPremultiply(qRgba(c.red(), c.green(), c.blue(), 235));
                           }
                       }
                       for (int k = count - 1; k >= 0; k--) {
                           layer->key.emplace_back(QColor{table[k].color}, QString{table[k].text});
                       }
                       result->layer = layer;
                   },
                   [this, result, mine, label, eddi] {
                       if (closed || mine != soilGeneration) {
                           return;
                       }
                       if (!result->layer) {
                           textOutlook.setText("No soil moisture grid came back" + (result->error.empty() ? std::string{"."} : ": " + result->error));
                           soilMap->setField(nullptr);
                           return;
                       }
                       soilMap->setField(result->layer);
                       const auto valid = QDate::fromString(QString::fromStdString(result->valid), "yyyyMMdd");
                       soilMap->setCaption(QString::fromStdString(label) + (valid.isValid() ? "\nvalid " + valid.toString("MMM d, yyyy") : QString{}));
                       textOutlook.setText(eddi ? std::string{"NOAA Physical Sciences Laboratory and Climate Prediction Center: the Evaporative Demand Drought Index (1/8 degree), how much more (red) or less (blue) the air is pulling water from the land than usual for the time of year, "
                                                              "in standard units. It rises before the soil dries, so it is an early warning. Wheel to zoom, drag to move, double click to fit the area."}
                                           : std::string{"NOAA Climate Prediction Center: the soil moisture percentile of the NLDAS land models' ensemble (1/8 degree), against 1979 to now. Wheel to zoom, drag to move, double click to fit the area."});
                   }};
}

void DroughtViewer::loadDaily() {
    if (states->empty() || dailyChart == nullptr) {
        return;
    }
    const int mine = ++dailyGeneration;
    const auto areas = selectedAreas();
    const std::string id = areaId;
    const std::string name = id == "US" ? "Contiguous United States" : (areas.empty() ? id : nameOf(areas));
    std::string stateName;
    if (id.size() == 5) {   // a county: the state it is in
        for (const auto& s : *states) {
            if (s.id == id.substr(0, 2)) {
                stateName = s.name;
            }
        }
    }
    // one series, or for several states one each, put together by their sizes
    std::vector<std::pair<DroughtDaily::Key, double>> parts;
    DroughtDaily::Key key;
    if (id.compare(0, 2, "S:") == 0) {
        for (const auto& a : areas) {
            if (DroughtDaily::keyFor(a.id, a.name, {}, key)) {
                parts.emplace_back(key, sizeOf(a));
            }
        }
    } else if (DroughtDaily::keyFor(id, name, stateName, key)) {
        parts.emplace_back(key, 1.0);
    }
    if (parts.empty()) {
        dailyChart->setMessage("NOAA's daily area averages are kept for the country, the states and the forecast offices; choose one of those.");
        textDaily.setText(string{});
        return;
    }
    const bool maximum = comboDailyElement.getIndex() == 0;
    static const int smoothDays[] = {1, 7, 14, 30};
    const int smooth = smoothDays[std::clamp(comboDailySmooth.getIndex(), 0, 3)];
    const auto today = QDate::currentDate().addDays(-1);   // (the files run to the day before)
    QDate from, to = today;
    switch (comboDailyPeriod.getIndex()) {
        case 1: from = today.addDays(-365); break;
        case 2: from = QDate{today.year() - 1, 1, 1}; to = QDate{today.year() - 1, 12, 31}; break;
        default: from = QDate{today.year(), 1, 1}; break;
    }
    dailyChart->setMessage("Loading the daily values (the first time of each month of the year takes a moment: its normal is made from the 30 files of 1991-2020 and kept for good)...");
    const bool fahrenheit = UIPreferences::unitsF;
    const bool several = parts.size() > 1;
    const QPointer<DroughtViewer> self{this};   // (the worker calls back through postToGui: this screen may be gone by then)
    new FutureVoid{this, [self, parts, several, maximum, from, to, smooth, mine, name, fahrenheit] {
        auto result = std::make_shared<std::vector<DroughtDaily::Point>>();
        auto error = std::make_shared<std::string>();
        bool ok = true;
        std::map<QDate, std::pair<double, double>> sum;   // day -> the departures by size, and the size that had a value
        double whole = 0.0;
        for (const auto& [part, size] : parts) {
            std::vector<DroughtDaily::Point> points;
            ok = ok && DroughtDaily::departures(part, maximum, from, to, smooth, points, *error);
            whole += size;
            for (const auto& p : points) {
                sum[p.date].first += p.departure * size;
                sum[p.date].second += size;
            }
        }
        for (const auto& [date, total] : sum) {
            if (total.second > 0.999 * whole) {   // only the days every one of them has
                result->push_back({date, total.first / total.second});
            }
        }
        if (ok && result->empty()) {
            ok = false;
            *error = "no daily values for this period yet";
        }
        postToGui(self, [self, ok, several, result, error, mine, name, maximum, smooth, fahrenheit] {
            const auto that = self.data();   // (on the interface thread: the screen is there)
            if (mine != that->dailyGeneration) {
                return;
            }
            if (!ok) {
                that->dailyChart->setMessage(QString::fromStdString(*error));
                return;
            }
            const double unit = fahrenheit ? 1.8 : 1.0;
            std::vector<DailyChart::Day> days;
            for (const auto& p : *result) {
                days.push_back({p.date, p.departure * unit});
            }
            const QString what = smooth == 1 ? "daily" : QString::number(smooth) + "-day mean of";
            that->dailyChart->setDays(days, QString::fromStdString(name) + ": " + what + " average " + (maximum ? "maximum" : "minimum") + " temperature, departure from the 1991-2020 normal", fahrenheit ? "\xC2\xB0" "F" : "\xC2\xB0" "C");
            that->textDaily.setText(string{"NOAA nClimGrid-Daily area averages (NCEI); the normal of each day is the mean of that day over 1991-2020. The last day is the one before today, "
                                     "as far as the files have it."} + (several ? "  Several states: each state's series, weighted by its size." : ""));
        });
    }, [] {}};
}
