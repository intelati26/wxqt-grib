// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#ifndef MRMSSECTIONVIEWER_H
#define MRMSSECTIONVIEWER_H

#include <QComboBox>
#include <QDateTime>
#include <QImage>
#include <QLabel>
#include <QPushButton>
#include "mrms/MrmsSection.h"
#include "ui/Window.h"

class MrmsSectionChart;

// The MRMS mosaic sliced along a line drawn on the map (MrmsSection): distance across, height up, coloured by the field chosen.
class MrmsSectionViewer : public Window {
public:
    // `when` invalid: the newest mosaic
    MrmsSectionViewer(Window * parent, const MrmsSection::Point& from, const MrmsSection::Point& to, const QDateTime& when = {});
    void showField(int field) { fieldBox->setCurrentIndex(field); }

private:
    void load();
    void closeEventCustom() override { closed = true; }
    MrmsSection::Point from;
    MrmsSection::Point to;
    QDateTime when;
    QComboBox * fieldBox{};
    QPushButton * reloadButton{};
    QLabel * status{};
    MrmsSectionChart * chart{};
    bool closed{false};
    bool loading{false};
};

#endif  // MRMSSECTIONVIEWER_H
