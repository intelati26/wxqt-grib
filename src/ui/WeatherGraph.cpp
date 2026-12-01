// *****************************************************************************
// * Copyright (c) 2020, 2021, 2022, 2023, 2024 joshua.tee@gmail.com. All rights reserved.
// *
// * Refer to the COPYING file for the official project for license.
// *****************************************************************************

#include "ui/ChartPainter.h"
#include "ui/WeatherGraph.h"
#include "ui/ChartExport.h"
#include <algorithm>
#include <cmath>
#include <QPainter>
#include <QPen>
#include <QBrush>
#include <QDateTime>
#include <QResizeEvent>
#include "objects/WString.h"

WeatherGraph::WeatherGraph(QWidget * parent) : QWidget(parent) {
    setMinimumSize(600, 400);
    ChartExport::install(this, "Forecast graph");
    axisFont.setPixelSize(10);
    labelFont.setPixelSize(11);
}

QWidget * WeatherGraph::getView() {
    return this;
}

void WeatherGraph::setData(const vector<string>& times, const vector<double>& temperatures,
                          const vector<double>& windSpeeds, const vector<double>& windDirections,
                          const vector<string>& conditions, const string& location) {
    locationName = location;
    dataPoints.clear();

    if (times.size() != temperatures.size() || times.size() != windSpeeds.size() ||
        times.size() != windDirections.size() || times.size() != conditions.size()) {
        return; // Data mismatch, clear
    }

    for (size_t i = 0; i < times.size(); ++i) {
        DataPoint point;
        point.time = static_cast<double>(i);   // hours from the first point; the text of the time (e.g. "Mon 10") labels the axis
        point.label = times[i];
        point.temperature = temperatures[i];
        point.windSpeed = windSpeeds[i];
        point.windDirection = windDirections[i];
        point.condition = conditions[i];
        dataPoints.push_back(point);
    }

    update();
}

void WeatherGraph::setCloudAndRain(const vector<std::pair<long long, double>>& cloudSeries, const vector<std::pair<long long, double>>& rainSeries) {
    cloud = cloudSeries;
    rain = rainSeries;
    update();
}

void WeatherGraph::setTimes(const vector<long long>& utc) {
    for (size_t i = 0; i < dataPoints.size() && i < utc.size(); i++) {
        dataPoints[i].utc = utc[i];
    }
}

void WeatherGraph::setPressure(const vector<UtilityOpenMeteoPressure::Sample>& samples) {
    pressure = samples;
    update();
}

void WeatherGraph::paintEvent(QPaintEvent *) {
    ChartPainter painter{this};
    painter.setRenderHint(QPainter::Antialiasing);
    painter.fillRect(rect(), QColor{250, 250, 250});

    if (dataPoints.empty()) {
        painter.setPen(QColor{100, 100, 100});
        painter.drawText(rect(), Qt::AlignCenter, "No data available");
        return;
    }

    // Find data ranges
    double timeLo = dataPoints[0].time;
    double timeHi = dataPoints[0].time;
    double tempLo = dataPoints[0].temperature;
    double tempHi = dataPoints[0].temperature;
    double windLo = dataPoints[0].windSpeed;
    double windHi = dataPoints[0].windSpeed;
    double windDirLo = dataPoints[0].windDirection;
    double windDirHi = dataPoints[0].windDirection;

    for (const auto& point : dataPoints) {
        timeLo = std::min(timeLo, point.time);
        timeHi = std::max(timeHi, point.time);
        tempLo = std::min(tempLo, point.temperature);
        tempHi = std::max(tempHi, point.temperature);
        windLo = std::min(windLo, point.windSpeed);
        windHi = std::max(windHi, point.windSpeed);
        windDirLo = std::min(windDirLo, point.windDirection);
        windDirHi = std::max(windDirHi, point.windDirection);
    }

    // Add some padding to ranges
    if (timeHi - timeLo < 1.0) {
        timeLo -= 0.5;
        timeHi += 0.5;
    }
    if (tempHi - tempLo < 2.0) {
        tempLo -= 1.0;
        tempHi += 1.0;
    }
    if (windHi - windLo < 5.0) {
        windLo -= 2.5;
        windHi += 2.5;
    }
    if (windDirHi - windDirLo < 10.0) {
        windDirLo -= 5.0;
        windDirHi += 5.0;
    }

    // Create plot area
    QRect plot{60, 40, width() - 120, height() - 130};

    // Draw grid and axes
    painter.setPen(QColor{225, 225, 225});
    painter.drawRect(plot);

    painter.setPen(QColor{60, 60, 60});
    painter.setFont(axisFont);

    // Time axis (bottom)
    const int labelEvery = std::max(1, static_cast<int>(dataPoints.size()) / std::max(1, plot.width() / 60));   // about 60 px per label
    for (size_t i = 0; i < dataPoints.size(); i += labelEvery) {
        const int x = plot.left() + plot.width() * (dataPoints[i].time - timeLo) / (timeHi - timeLo);
        painter.drawLine(x, plot.bottom(), x, plot.bottom() + 5);
        painter.drawText(x - 20, plot.bottom() + 15, QString::fromStdString(dataPoints[i].label));
    }

    // Temperature axis (left)
    int tempSteps = 5;
    for (int i = 0; i <= tempSteps; ++i) {
        double temp = tempLo + (tempHi - tempLo) * i / tempSteps;
        int y = plot.bottom() - plot.height() * i / tempSteps;
        painter.drawLine(plot.left() - 5, y, plot.left(), y);
        painter.drawText(8, y + 4, QString::number(temp, 'f', 1));
    }

    // Wind speed axis (right)
    int windSteps = 5;
    for (int i = 0; i <= windSteps; ++i) {
        double wind = windLo + (windHi - windLo) * i / windSteps;
        int y = plot.bottom() - plot.height() * i / windSteps;
        painter.drawLine(plot.right() + 2, y, plot.right() - 2, y);
        painter.drawText(plot.right() - 8, y + 4, QString::number(wind, 'f', 1));
    }

    // the NWS grid's sky cover (a grey band from the bottom of the plot, up to a third of its height at 100 per cent) and the rain of each hour (blue bars from the bottom, tallest bar a third of the height)
    double rainTotal = 0.0, rainMost = 0.0, cloudSum = 0.0;
    int cloudCount = 0;
    {
        const long long first = dataPoints.front().utc, last = dataPoints.back().utc;
        const double hourWidth = std::max(1.0, plot.width() * 1.0 / (timeHi - timeLo));
        const auto xOf = [&] (long long utc) { return plot.left() + plot.width() * ((utc - first) / 3600.0 + timeLo - timeLo) / (timeHi - timeLo); };
        if (first != 0 && !cloud.empty()) {
            QPolygonF area;
            for (const auto& [utc, percent] : cloud) {
                if (utc < first || utc > last) {
                    continue;
                }
                if (area.isEmpty()) {
                    area << QPointF(xOf(utc), plot.bottom());
                }
                area << QPointF(xOf(utc), plot.bottom() - plot.height() / 3.0 * percent / 100.0);
                cloudSum += percent;
                cloudCount++;
            }
            if (area.size() > 2) {
                area << QPointF(area.last().x(), plot.bottom());
                painter.setPen(Qt::NoPen);
                painter.setBrush(QColor{150, 160, 175, 90});
                painter.drawPolygon(area);
            }
        }
        if (first != 0 && !rain.empty()) {
            for (const auto& [utc, inches] : rain) {
                if (utc >= first && utc <= last) {
                    rainTotal += inches;
                    rainMost = std::max(rainMost, inches);
                }
            }
            const double scale = std::max(0.05, rainMost);
            painter.setPen(Qt::NoPen);
            painter.setBrush(QColor{40, 120, 220, 190});
            for (const auto& [utc, inches] : rain) {
                if (utc < first || utc > last || inches <= 0.0) {
                    continue;
                }
                const double h = std::max(2.0, plot.height() / 3.0 * inches / scale);
                painter.drawRect(QRectF(xOf(utc) - hourWidth * 0.4, plot.bottom() - h, hourWidth * 0.8, h));
            }
        }
        painter.setBrush(Qt::NoBrush);
    }

    // Draw temperature line (red)
    painter.setPen(QPen{QColor{220, 50, 50}, 3.0});
    QPointF prev;
    bool havePrev = false;
    for (const auto& point : dataPoints) {
        int x = plot.left() + plot.width() * (point.time - timeLo) / (timeHi - timeLo);
        int y = plot.bottom() - plot.height() * (point.temperature - tempLo) / (tempHi - tempLo);
        if (havePrev) {
            painter.drawLine(prev, QPointF(x, y));
        }
        prev = QPointF(x, y);
        havePrev = true;
    }

    // Draw wind speed line (blue)
    painter.setPen(QPen{QColor{50, 50, 220}, 2.0});
    havePrev = false;
    for (const auto& point : dataPoints) {
        int x = plot.left() + plot.width() * (point.time - timeLo) / (timeHi - timeLo);
        int y = plot.bottom() - plot.height() * (point.windSpeed - windLo) / (windHi - windLo);
        if (havePrev) {
            painter.drawLine(prev, QPointF(x, y));
        }
        prev = QPointF(x, y);
        havePrev = true;
    }

    // sea level pressure (green): the samples inside the graph's hours, on an axis of their own outside the plot on the right
    {
        const long long first = dataPoints.front().utc, last = dataPoints.back().utc;
        vector<std::pair<double, double>> shown;   // (hours from the first point, hPa)
        double pLo = 0.0, pHi = 0.0;
        if (first != 0) {
            for (const auto& s : pressure) {
                if (s.utc < first || s.utc > last) {
                    continue;
                }
                shown.emplace_back((s.utc - first) / 3600.0 + timeLo, s.hPa);
                pLo = shown.size() == 1 ? s.hPa : std::min(pLo, s.hPa);
                pHi = shown.size() == 1 ? s.hPa : std::max(pHi, s.hPa);
            }
        }
        if (shown.size() >= 2) {
            pLo = std::floor(pLo / 2.0) * 2.0 - 1.0;
            pHi = std::ceil(pHi / 2.0) * 2.0 + 1.0;
            if (pHi - pLo < 8.0) {
                const double mid = (pHi + pLo) / 2.0;
                pLo = mid - 4.0;
                pHi = mid + 4.0;
            }
            const QColor green{20, 150, 70};
            painter.setPen(green);
            painter.setFont(axisFont);
            for (int i = 0; i <= 4; ++i) {
                const double value = pLo + (pHi - pLo) * i / 4.0;
                painter.drawText(plot.right() + 24, plot.bottom() - plot.height() * i / 4 + 4, QString::number(value, 'f', 0));
            }
            painter.setPen(QPen{green, 2.0});
            QPolygonF line;
            for (const auto& [t, hPa] : shown) {
                line << QPointF(plot.left() + plot.width() * (t - timeLo) / (timeHi - timeLo), plot.bottom() - plot.height() * (hPa - pLo) / (pHi - pLo));
            }
            painter.drawPolyline(line);
            painter.setBrush(green);
            for (const auto& point : line) {
                painter.drawEllipse(point, 3.0, 3.0);
            }
            painter.setBrush(Qt::NoBrush);
            painter.setPen(QColor{40, 40, 40});
            painter.setFont(labelFont);
            painter.drawText(plot.left() + plot.width() / 2, plot.bottom() + 45, "Sea level pressure: hPa every 3 hours (green line, right edge; Open-Meteo)");
        }
    }

    // Draw legend
    painter.setPen(QColor{40, 40, 40});
    painter.setFont(labelFont);
    painter.drawText(10, plot.bottom() + 25, QString::fromStdString("Location: " + locationName));
    painter.drawText(10, plot.bottom() + 45, "Temperature: °F (red line)");
    painter.drawText(10, plot.bottom() + 65, "Wind Speed: mph (blue line)");
    if (cloudCount > 0 || rainTotal > 0.0 || !rain.empty()) {
        QString text = "NWS grid:";
        if (cloudCount > 0) {
            text += QString{" sky cover %1% on average (grey band)"}.arg(static_cast<int>(std::lround(cloudSum / cloudCount)));
        }
        if (!rain.empty()) {
            text += QString{"%1 rain %2 in in all, the most %3 in an hour (blue bars; a period's total spread over its hours)"}.arg(cloudCount > 0 ? ";" : "").arg(rainTotal, 0, 'f', 2).arg(rainMost, 0, 'f', 2);
        }
        painter.drawText(10, plot.bottom() + 85, text);
    }

    // Add condition labels for some points
    painter.setPen(QColor{80, 80, 80});
    const size_t conditionEvery = std::max<size_t>(1, dataPoints.size() / std::max(1, plot.width() / 110));
    for (size_t i = 0; i < dataPoints.size(); i += conditionEvery) {
        const auto& point = dataPoints[i];
        int x = plot.left() + plot.width() * (point.time - timeLo) / (timeHi - timeLo);
        int y = plot.top() - 20;
        painter.drawText(x - 20, y, QString::fromStdString(point.condition));
    }
}

void WeatherGraph::resizeEvent(QResizeEvent * event) {
    QWidget::resizeEvent(event);
    update();
}
