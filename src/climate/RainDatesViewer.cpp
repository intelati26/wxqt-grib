// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#include "climate/RainDatesViewer.h"
#include <algorithm>
#include <memory>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTimeZone>
#include <QVBoxLayout>
#include "objects/FutureVoid.h"
#include "ui/UiStandards.h"
#include "objects/URL.h"
#include "util/Utility.h"

namespace {
    const QDate earliest{2001, 1, 1};
    const char * const kinds[3] = {"Total", "Departure from average", "Percent of average"};

    QString folder() {
        return QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + "/rain-dates";
    }

    QString fileOf(const std::string& url) {
        return folder() + "/" + QString::fromLatin1(QCryptographicHash::hash(QByteArray::fromStdString(url), QCryptographicHash::Sha1).toHex()) + ".png";
    }

    // a stretch that ended before yesterday no longer changes; one that reaches the last days fills in, and is asked for again after 3 hours
    bool fresh(const QString& path, const QDate& last, const QDate& today) {
        const QFileInfo info{path};
        return info.isFile() && info.size() > 8 && info.lastModified().secsTo(QDateTime::currentDateTime()) < (last < today.addDays(-1) ? 30LL * 86400 : 3LL * 3600);
    }

    void keep(const QString& path, const QByteArray& png) {
        QDir{}.mkpath(folder());
        QSaveFile out{path};
        if (out.open(QIODevice::WriteOnly)) {
            out.write(png);
            out.commit();
        }
        const auto files = QDir{folder()}.entryInfoList({"*.png"}, QDir::Files, QDir::Time);   // (the newest first)
        for (qsizetype i = 40; i < files.size(); i++) {
            QFile::remove(files[i].absoluteFilePath());
        }
    }
}

std::string RainDatesViewer::url(const std::string& area, int kind, const QDate& first, const QDate& last) {
    static const char * const measure[3] = {"acc", "dep", "per"};
    static const char * const colors[3] = {"plasma", "RdBu", "RdBu"};
    const int k = std::clamp(kind, 0, 2);
    return "https://mesonet.agron.iastate.edu/plotting/auto/plot/84/sector:" + area + "::src:mrms::opt:" + measure[k] + "::ptype:g::sdate:" + first.toString("yyyy-MM-dd").toStdString() +
           "::edate:" + last.toString("yyyy-MM-dd").toStdString() + "::cmap:" + colors[k] + "::_r:169::dpi:150.png";
}

QDate RainDatesViewer::today() {
    const QTimeZone central{"America/Chicago"};
    const auto now = QDateTime::currentDateTimeUtc();
    return (central.isValid() ? now.toTimeZone(central) : now.addSecs(-6 * 3600)).date();
}

RainDatesViewer::RainDatesViewer(Window * parent) : Window{parent} {
    setAttribute(Qt::WA_DeleteOnClose);
    setTitle("Rain between two dates (MRMS, drawn by Iowa State's IEM)");
    auto * page = new QWidget{this};
    auto * column = new QVBoxLayout{page};
    auto * row = new QHBoxLayout;
    areaBox = UiStandards::combo(page);
    areaBox->addItem("United States", "conus");
    for (const char * state : {"AL", "AZ", "AR", "CA", "CO", "CT", "DE", "FL", "GA", "ID", "IL", "IN", "IA", "KS", "KY", "LA", "ME", "MD", "MA", "MI", "MN", "MS", "MO", "MT", "NE", "NV", "NH", "NJ",
                               "NM", "NY", "NC", "ND", "OH", "OK", "OR", "PA", "RI", "SC", "SD", "TN", "TX", "UT", "VT", "VA", "WA", "WV", "WI", "WY"}) {
        areaBox->addItem(state, state);
    }
    areaBox->setCurrentIndex(std::max(0, areaBox->findData(QString::fromStdString(Utility::readPref("RAIN_DATES_AREA", "conus")))));
    kindBox = UiStandards::combo(page);
    for (const auto * kind : kinds) {
        kindBox->addItem(kind);
    }
    kindBox->setCurrentIndex(std::clamp(Utility::readPrefInt("RAIN_DATES_KIND", 0), 0, 2));
    quickBox = UiStandards::combo(page);
    quickBox->addItems({"Dates...", "Last 7 days", "Last 14 days", "Last 30 days", "This month so far", "Last month", "This year so far"});
    const auto dateBox = [page] (const char * prefix) {
        auto * edit = new QDateEdit{page};
        edit->setCalendarPopup(true);
        edit->setDisplayFormat("yyyy-MM-dd");
        edit->setMinimumDate(earliest);
        edit->setMaximumDate(today());
        edit->setToolTip(prefix);
        return edit;
    };
    firstEdit = dateBox("The first day");
    lastEdit = dateBox("The last day");
    setDays(today().addDays(-7), today().addDays(-1));
    drawButton = new QPushButton{"Draw", page};
    row->addWidget(areaBox);
    row->addWidget(kindBox);
    row->addWidget(quickBox);
    row->addWidget(firstEdit);
    row->addWidget(new QLabel{"to", page});
    row->addWidget(lastEdit);
    row->addWidget(drawButton);
    row->addStretch(1);
    column->addLayout(row);
    status = new QLabel{"Both days are counted, each a whole US Central day. Press Draw: the map usually takes a few seconds, half a minute when Iowa State is busy. Right click it to save it.", page};
    status->setWordWrap(true);
    column->addWidget(status);
    picture = new ZoomImage{this};
    column->addWidget(picture, 1);
    QObject::connect(quickBox, &QComboBox::activated, this, [this] (int which) {
        const auto now = today(), yesterday = now.addDays(-1);
        const QDate month{now.year(), now.month(), 1};
        switch (which) {
            case 1: setDays(now.addDays(-7), yesterday); break;
            case 2: setDays(now.addDays(-14), yesterday); break;
            case 3: setDays(now.addDays(-30), yesterday); break;
            case 4: setDays(month, now); break;
            case 5: setDays(month.addMonths(-1), month.addDays(-1)); break;
            case 6: setDays(QDate{now.year(), 1, 1}, now); break;
            default: return;
        }
        draw();
    });
    QObject::connect(drawButton, &QPushButton::clicked, this, [this] { quickBox->setCurrentIndex(0); draw(); });
    setCentralWidget(page);
    resize(1180, 780);
    show();
}

void RainDatesViewer::setDays(const QDate& first, const QDate& last) {
    firstEdit->setDate(first);
    lastEdit->setDate(last);
}

void RainDatesViewer::draw() {
    if (busy) {
        return;
    }
    if (firstEdit->date() > lastEdit->date()) {   // (picked the other way round)
        setDays(lastEdit->date(), firstEdit->date());
    }
    const auto first = firstEdit->date(), last = lastEdit->date();
    const auto area = areaBox->currentData().toString().toStdString();
    const int kind = kindBox->currentIndex();
    Utility::writePref("RAIN_DATES_AREA", area);
    Utility::writePrefInt("RAIN_DATES_KIND", kind);
    const auto address = url(area, kind, first, last);
    const auto path = fileOf(address);
    const QString what = QString{kinds[kind]} + ", " + areaBox->currentText() + ", " + first.toString("yyyy-MM-dd") + " to " + last.toString("yyyy-MM-dd") + " (US Central days)";
    const auto day = today();
    const auto png = std::make_shared<QByteArray>();
    const auto code = std::make_shared<int>(0);
    busy = true;
    drawButton->setEnabled(false);
    quickBox->setEnabled(false);
    status->setText("Iowa State is drawing: " + what + " ...");
    new FutureVoid{this, [address, path, last, day, png, code] {
        if (fresh(path, last, day)) {
            if (QFile in{path}; in.open(QIODevice::ReadOnly)) {
                *png = in.readAll();
                return;
            }
        }
        auto got = URL::getBytesWithStatus(address, *code);
        if (got.startsWith("\x89PNG") && *code == 200) {   // (a refusal is a picture too, with its reason, under another status)
            keep(path, got);
            *png = got;
        }
    }, [this, what, png, code] {
        if (closed) {
            return;
        }
        busy = false;
        drawButton->setEnabled(true);
        quickBox->setEnabled(true);
        if (png->isEmpty()) {
            status->setText("No map came for: " + what + (*code > 0 ? ". Iowa State's server answered " + QString::number(*code) : QString{". Iowa State's server could not be reached"}) + "; try again in a few minutes.");
            return;
        }
        picture->setBytes(*png);
        status->setText(what);
    }};
}
