// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#ifndef RAINDATESVIEWER_H
#define RAINDATESVIEWER_H

#include <string>
#include <QByteArray>
#include <QComboBox>
#include <QDate>
#include <QDateEdit>
#include <QLabel>
#include <QPushButton>
#include "ui/Window.h"
#include "ui/ZoomImage.h"

// The rain that fell between two dates (2001 on): the total, or against the average, over the country or a state. The map is made by Iowa State's Iowa Environmental Mesonet (its
// Autoplot 84) from the MRMS radar estimates. Asked for only when Draw is pressed, one map at a time, and a map drawn before is read from the disk.
class RainDatesViewer : public Window {
public:
    explicit RainDatesViewer(Window * parent);
    // the address of a map: area "conus" or a state ("IA"), kind 0 total, 1 departure from average, 2 percent of average; the days are whole US Central days
    static std::string url(const std::string& area, int kind, const QDate& first, const QDate& last);

private:
    void draw();
    void setDays(const QDate& first, const QDate& last);
    void closeEventCustom() override { closed = true; }
    static QDate today();        // the day it is in US Central time
    QComboBox * areaBox{};
    QComboBox * kindBox{};
    QComboBox * quickBox{};
    QDateEdit * firstEdit{};
    QDateEdit * lastEdit{};
    QPushButton * drawButton{};
    QLabel * status{};
    ZoomImage * picture{};
    bool busy{false};
    bool closed{false};
};

#endif  // RAINDATESVIEWER_H
