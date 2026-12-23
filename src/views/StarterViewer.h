// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#ifndef STARTERVIEWER_H
#define STARTERVIEWER_H

#include <string>
#include <QComboBox>
#include <QLabel>
#include <QVBoxLayout>
#include "ui/Window.h"
#include "views/StarterViews.h"

// "Start from...": a card for each starter view (StarterViews.h) with a button for its map and one for each of its sets of charts.
class StarterViewer : public Window {
public:
    explicit StarterViewer(Window * parent);
    static bool atStart();   // the person asked for this window when the program starts
    static void openMap(Window * parent, const StarterViews::View&, bool atPlace);
    static void openCharts(Window * parent, const StarterViews::View&, size_t set, bool atPlace);

private:
    void fill();
    void editOwn();

    Window * home;
    QComboBox * area{};
    QLabel * problemsLabel{};
    QWidget * list{};
    QVBoxLayout * listColumn{};
};

#endif  // STARTERVIEWER_H
