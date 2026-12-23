// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#include "models/BufkitRunsViewer.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>
#include <QPainter>
#include <QPolygonF>
#include <QTimeZone>
#include <QWidget>
#include "objects/FutureVoid.h"
#include "settings/UIPreferences.h"
#include "ui/ChartPainter.h"

namespace {
    // the fields of the window, in the order of its list
    enum Field { Dewpoint, Temperature, Wind, Pressure, Rain, Cloud };
    const int rainHours = 12;   // (the period the NBM bulletins have at every range)
    struct FieldInfo {
        const char * label;
        const char * words;   // in the title
        const char * code;    // of the NBM bulletins; "": they do not carry it
    };
    const std::vector<FieldInfo>& fields() {
        static const std::vector<FieldInfo> all{{"Surface dewpoint", "surface dewpoint", "DPT"}, {"Surface temperature", "surface temperature", "TMP"}, {"Surface wind speed", "surface wind speed", "WSP"},
                                                {"Sea level pressure", "sea level pressure", ""}, {"Precipitation, 12 hours", "precipitation of the 12 hours", "Q12"}, {"Cloud cover", "cloud cover", "SKY"}};
        return all;
    }
    std::vector<std::string> fieldLabels() {
        std::vector<std::string> out;
        for (const auto& f : fields()) {
            out.emplace_back(f.label);
        }
        return out;
    }
}

class RunsCanvas : public QWidget {
public:
    explicit RunsCanvas(QWidget * parent) : QWidget{parent} { setMinimumSize(560, 340); }

    struct Dot {
        QString label;   // "Mon 12Z" (the run)
        double value;    // NaN: the run does not have the valid time
        double spread{std::nan("")};   // one standard deviation of the run's own blend (the NBM bulletins), drawn as a band; NaN none
    };

    // `least`: the least room over and under the dots; `floor` and `ceiling`: what the field cannot go past (NaN: none); `newDecimals`: of the numbers at the dots
    void set(const QString& newTitle, const QString& newUnit, const std::vector<Dot>& newDots, double least, double newFloor, double newCeiling, int newDecimals) {
        leastPad = least;
        floor = newFloor;
        ceiling = newCeiling;
        decimals = newDecimals;
        note.clear();
        title = newTitle;
        unit = newUnit;
        dots = newDots;
        update();
    }

    void say(const QString& words) {   // nothing to draw, and why
        dots.clear();
        note = words;
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override {
        ChartPainter painter{this};
        painter.setRenderHint(QPainter::Antialiasing);
        painter.fillRect(rect(), QColor{250, 250, 250});
        const QRect plot{74, 30, width() - 74 - 24, height() - 30 - 58};
        painter.setPen(QColor{60, 60, 60});
        painter.drawRect(plot);
        painter.drawText(QRect{plot.left(), 6, plot.width(), 20}, Qt::AlignLeft | Qt::AlignVCenter, title);
        double lo = std::numeric_limits<double>::infinity(), hi = -std::numeric_limits<double>::infinity();
        for (const auto& dot : dots) {
            if (!std::isnan(dot.value)) {
                const double s = std::isnan(dot.spread) ? 0.0 : dot.spread;
                lo = std::min(lo, dot.value - s);
                hi = std::max(hi, dot.value + s);
            }
        }
        if (!std::isfinite(lo)) {
            painter.drawText(plot, Qt::AlignCenter, !note.isEmpty() ? note : dots.empty() ? "loading..." : "no run has this valid time");
            return;
        }
        const double pad = std::max(leastPad, (hi - lo) * 0.2);
        lo -= pad;
        hi += pad;
        if (!std::isnan(floor)) {
            lo = std::max(lo, floor);
        }
        if (!std::isnan(ceiling)) {   // (a little over it, for the numbers at the dots)
            hi = std::min(hi, ceiling + (ceiling - lo) * 0.08);
        }
        const auto xAt = [&] (size_t i) { return plot.left() + plot.width() * (static_cast<double>(i) + 0.5) / static_cast<double>(dots.size()); };
        const auto yAt = [&] (double v) { return plot.bottom() - plot.height() * (v - lo) / (hi - lo); };
        const double rawStep = (hi - lo) / 5.0, magnitude = std::pow(10.0, std::floor(std::log10(rawStep))), fraction = rawStep / magnitude;
        const double step = magnitude * (fraction < 1.5 ? 1.0 : fraction < 3.5 ? 2.0 : fraction < 7.5 ? 5.0 : 10.0);
        painter.setPen(QPen{QColor{215, 215, 215}, 1.0});
        for (double tick = std::ceil(lo / step) * step; tick <= hi; tick += step) {
            painter.drawLine(QPointF{static_cast<double>(plot.left()), yAt(tick)}, QPointF{static_cast<double>(plot.right()), yAt(tick)});
            painter.setPen(QColor{60, 60, 60});
            painter.drawText(QRectF{10.0, yAt(tick) - 9.0, 58.0, 18.0}, Qt::AlignRight | Qt::AlignVCenter, QString::number(tick, 'f', step < 0.1 ? 2 : step < 1.0 ? 1 : 0));
            painter.setPen(QPen{QColor{215, 215, 215}, 1.0});
        }
        painter.setPen(QColor{60, 60, 60});
        painter.save();
        painter.translate(14, plot.center().y());
        painter.rotate(-90);
        painter.drawText(QRect{-80, -10, 160, 20}, Qt::AlignCenter, unit);
        painter.restore();
        // the spread of each run's own blend (one standard deviation): a band between the runs that have one
        {
            QPolygonF upper, lower;
            for (size_t i = 0; i < dots.size(); i++) {
                if (std::isnan(dots[i].value) || std::isnan(dots[i].spread)) {
                    continue;
                }
                upper << QPointF{xAt(i), yAt(dots[i].value + dots[i].spread)};
                lower.prepend(QPointF{xAt(i), yAt(dots[i].value - dots[i].spread)});
            }
            if (upper.size() >= 2) {
                painter.setPen(Qt::NoPen);
                painter.setBrush(QColor{100, 140, 200, 55});
                painter.drawPolygon(upper + lower);
                painter.setBrush(Qt::NoBrush);
            }
        }
        // the line through the runs that have the time, the newest run's dot larger and in red
        QPointF last;
        bool have = false;
        painter.setPen(QPen{QColor{70, 110, 170}, 2.0});
        for (size_t i = 0; i < dots.size(); i++) {
            if (std::isnan(dots[i].value)) {
                continue;
            }
            const QPointF at{xAt(i), yAt(dots[i].value)};
            if (have) {
                painter.drawLine(last, at);
            }
            last = at;
            have = true;
        }
        size_t newest = dots.size();
        for (size_t i = dots.size(); i-- > 0;) {
            if (!std::isnan(dots[i].value)) {
                newest = i;
                break;
            }
        }
        const size_t every = std::max<size_t>(1, static_cast<size_t>(std::ceil(dots.size() * 62.0 / std::max(1, plot.width()))));
        const bool numbers = dots.size() <= 14;
        for (size_t i = 0; i < dots.size(); i++) {
            painter.setPen(QColor{60, 60, 60});
            if (i % every == 0 || i + 1 == dots.size()) {
                painter.drawText(QRectF{xAt(i) - 40.0, static_cast<double>(plot.bottom()) + 6.0, 80.0, 32.0}, Qt::AlignHCenter | Qt::AlignTop, dots[i].label);
            }
            if (std::isnan(dots[i].value)) {
                painter.setPen(QColor{140, 140, 140});
                painter.drawText(QRectF{xAt(i) - 40.0, static_cast<double>(plot.bottom()) + 24.0, 80.0, 16.0}, Qt::AlignCenter, "not in run");
                continue;
            }
            const bool isNewest = i == newest;
            painter.setPen(QPen{isNewest ? QColor{190, 30, 30} : QColor{70, 110, 170}, 1.0});
            painter.setBrush(isNewest ? QColor{210, 50, 50} : QColor{100, 140, 200});
            const double radius = isNewest ? 6.0 : 4.5;
            painter.drawEllipse(QPointF{xAt(i), yAt(dots[i].value)}, radius, radius);
            if (numbers || isNewest) {
                painter.setPen(QColor{40, 40, 40});
                painter.drawText(QRectF{xAt(i) - 30.0, yAt(dots[i].value) - 26.0, 60.0, 16.0}, Qt::AlignCenter, QString::number(dots[i].value, 'f', decimals));
            }
        }
    }

private:
    QString title, unit, note;
    double leastPad{1.5}, floor{std::nan("")}, ceiling{std::nan("")};
    int decimals{1};
    std::vector<Dot> dots;
};

BufkitRunsViewer::BufkitRunsViewer(Window * parent, const string& model, const string& station, const QDateTime& validUtc)
    : Window{parent}
    , model{model}
    , station{station}
    , valid{validUtc}
    , textInfo{this}
    , comboField{this, fieldLabels()}
    , comboSource{this, {model + " BUFKIT (the last 4 cycles)", "NBM text bulletins (every 6 h, to 11 days)"}}
    , canvas{new RunsCanvas{this}}
{
    setTitle("Run to run - " + model + " " + station);
    comboField.connect([this] { comboSource.getIndex() == 1 ? startBlend() : showField(); });
    comboSource.connect([this] { comboSource.getIndex() == 1 ? startBlend() : start(); });
    rowTop.addWidget(textInfo, 1);
    rowTop.addWidget(comboSource);
    rowTop.addWidget(comboField);
    box.addLayout(rowTop);
    box.addWidgetReal(canvas, 1, Qt::Alignment{});
    box.getAndShow(this);
    setSize(820, 460);
    start();
}

void BufkitRunsViewer::useBlend() {
    comboSource.block();
    comboSource.setIndex(1);
    comboSource.unblock();
    startBlend();
}

void BufkitRunsViewer::showNumber(int field) {
    comboField.setIndex(static_cast<size_t>(std::clamp(field, 0, static_cast<int>(fields().size()) - 1)));
}

void BufkitRunsViewer::closeEventCustom() {
    closed = true;
    generation += 1;
}

void BufkitRunsViewer::start() {
    generation += 1;
    const int thisGeneration = generation;
    textInfo.setText(QString::fromStdString(model + " " + station + " - fetching every run (about 0.5 MB each)..."));
    auto result = std::make_shared<std::vector<UtilityBufkit::Run>>();
    auto error = std::make_shared<string>();
    auto ok = std::make_shared<bool>(false);
    const auto m = model, s = station;
    new FutureVoid{this,
        [result, error, ok, m, s] { *ok = UtilityBufkit::fetchRuns(m, s, *result, *error); },
        [this, result, error, ok, thisGeneration] {
            if (closed || thisGeneration != generation) {
                return;
            }
            if (!*ok) {
                textInfo.setText(QString::fromStdString(*error));
                return;
            }
            runs = std::move(*result);
            showField();
        }};
}

void BufkitRunsViewer::startBlend() {
    generation += 1;
    const int thisGeneration = generation;
    blendCode = fields()[static_cast<size_t>(std::max(0, comboField.getIndex()))].code;
    if (blendCode.empty()) {
        blendRuns.clear();
        showField();
        return;
    }
    textInfo.setText(QString::fromStdString(station + " - reading the NBM bulletins of every run (a few range reads each)..."));
    auto result = std::make_shared<std::vector<NbmText::RunValue>>();
    auto error = std::make_shared<string>();
    auto ok = std::make_shared<bool>(false);
    const auto s = station, code = blendCode;
    const qint64 at = valid.toSecsSinceEpoch();
    new FutureVoid{this,
        [result, error, ok, s, code, at] { *ok = NbmText::runsAt(s, at, code, *result, *error); },
        [this, result, error, ok, thisGeneration] {
            if (closed || thisGeneration != generation) {
                return;
            }
            if (!*ok) {
                blendRuns.clear();
                textInfo.setText(QString::fromStdString(*error));
                return;
            }
            blendRuns = std::move(*result);
            showField();
        }};
}

void BufkitRunsViewer::showField() {
    const int field = std::max(0, comboField.getIndex());
    const auto& info = fields()[static_cast<size_t>(field)];
    const bool fahrenheit = UIPreferences::unitsF;
    const bool degrees = field == Dewpoint || field == Temperature;
    const QString unit = degrees ? (fahrenheit ? "degrees F" : "degrees C") : field == Wind ? "knots" : field == Pressure ? "mb" : field == Rain ? "inches" : "percent";
    const double none = std::nan("");
    const auto put = [&] (const QString& title, const std::vector<RunsCanvas::Dot>& dots) {
        canvas->set(title, unit, dots, field == Rain ? 0.05 : field == Cloud ? 10.0 : 1.5, field == Rain || field == Cloud || field == Wind ? 0.0 : none, field == Cloud ? 100.0 : none,
                    field == Rain ? 2 : field == Cloud ? 0 : 1);
    };
    const auto when = [this, field] {   // a period ends at the valid time, the rest are at it
        return QString{field == Rain ? " to " : " valid "} + valid.toLocalTime().toString("ddd d MMM h:mm AP");
    };
    if (comboSource.getIndex() == 1) {   // the blend's bulletins: the code the runs were read for must be the field on view
        const string code = info.code;
        if (code.empty()) {
            generation += 1;   // (a read still on its way is of another field)
            canvas->say("The NBM bulletins have no sea level pressure.\nChoose the BUFKIT runs, or another field.");
            textInfo.setText(QString::fromStdString("NBM " + station));
            return;
        }
        if (code != blendCode) {
            startBlend();
            return;
        }
        std::vector<RunsCanvas::Dot> dots;
        for (const auto& run : blendRuns) {
            double value = run.value;
            if (degrees && !fahrenheit) {
                value = (value - 32.0) / 1.8;
            } else if (field == Rain) {   // (hundredths of an inch)
                value /= 100.0;
            }
            const auto cycle = QDateTime::fromSecsSinceEpoch(run.cycle, QTimeZone::utc());
            QString label = cycle.toString("d HH") + "Z";
            if (run.columnTime != valid.toSecsSinceEpoch()) {   // (the nearest column, not the hour asked for)
                label += QString{"\n%1Z"}.arg(QDateTime::fromSecsSinceEpoch(run.columnTime, QTimeZone::utc()).toString("d HH"));
            }
            double spread = none;
            if (run.spread != NbmText::missing) {
                spread = run.spread;   // (a spread is a difference: no offset when the degrees change)
                if (degrees && !fahrenheit) {
                    spread /= 1.8;
                }
            }
            dots.push_back({label, value, spread});
        }
        put(QString::fromStdString("NBM " + station + ": " + info.words) + when() + (field == Rain ? "" : " (band: 1 standard deviation)"), dots);
        textInfo.setText(QString{"NBM %1, valid %2: %3 runs"}.arg(QString::fromStdString(station), valid.toLocalTime().toString("ddd h:mm AP")).arg(blendRuns.size()));
        return;
    }
    const string wanted = valid.toUTC().toString("yyMMdd/HHmm").toStdString();
    bool computed = false, carried = false;   // the pressure worked out here; the field in some run at some hour
    std::vector<RunsCanvas::Dot> dots;
    for (const auto& run : runs) {
        RunsCanvas::Dot dot{QString::fromStdString(run.runTime), none};
        const QDateTime runAt{QDate{2000 + std::atoi(run.runTime.substr(0, 2).c_str()), std::atoi(run.runTime.substr(2, 2).c_str()), std::atoi(run.runTime.substr(4, 2).c_str())},
                              QTime{std::atoi(run.runTime.substr(7, 2).c_str()), 0}, QTimeZone::utc()};
        dot.label = runAt.toUTC().toString("ddd HH") + "Z";
        if (field >= Pressure) {
            carried = carried || std::any_of(run.surface.begin(), run.surface.end(), [field] (const auto& row) {
                return !std::isnan(field == Pressure ? row.second.seaLevelPressure : field == Rain ? row.second.precipitation : row.second.cloud);
            });
            if (const auto row = run.surface.find(wanted); row != run.surface.end()) {
                dot.value = field == Pressure ? row->second.seaLevelPressure : field == Rain ? run.precipitationTo(wanted, rainHours) / 25.4 : row->second.cloud;
                computed = computed || (field == Pressure && row->second.seaLevelComputed);
            }
        } else if (const auto at = std::find(run.validTimes.begin(), run.validTimes.end(), wanted); at != run.validTimes.end()) {
            const auto& profile = run.profiles[static_cast<size_t>(at - run.validTimes.begin())];
            const auto i = static_cast<size_t>(profile.sfc);
            if (i < profile.size()) {
                const double value = field == Dewpoint ? profile.dwpc[i] : field == Temperature ? profile.tmpc[i] : profile.wspd[i];
                if (value > -9000.0) {
                    dot.value = degrees && fahrenheit ? value * 1.8 + 32.0 : value;
                }
            }
        }
        dots.push_back(dot);
    }
    if (field >= Pressure && !carried && !runs.empty()) {
        canvas->say(QString::fromStdString("The " + model + " BUFKIT files have no " + (field == Cloud ? "cloud cover" : field == Rain ? "precipitation" : "sea level pressure") + "."));
    } else {
        put(QString::fromStdString(model + " " + station + ": " + info.words) + when() + (computed ? ", by run (UTC), from station pressure" : ", by run (UTC, oldest first)"), dots);
    }
    textInfo.setText(QString{"%1 %2, valid %3: %4 runs"}.arg(QString::fromStdString(model), QString::fromStdString(station), valid.toLocalTime().toString("ddd h:mm AP")).arg(runs.size()));
}
