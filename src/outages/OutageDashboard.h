// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#ifndef OUTAGEDASHBOARD_H
#define OUTAGEDASHBOARD_H

#include <memory>
#include <QComboBox>
#include <QLabel>
#include <QLineEdit>
#include <QTabWidget>
#include <QTableWidget>
#include "outages/CountyShapes.h"
#include "outages/OdinOutages.h"
#include "ui/Window.h"

// The power outages reported to ODIN as tables: the totals, then the counties, the states and the utilities, every column sortable, a state
// and a filter to narrow them, and the utilities' last reports (which are current, which have gone quiet, which had a problem) so a gap is
// never read as "no outages". Read again every 10 minutes while open. A county's double-click opens the Master Map there with the outages on.
class OutageDashboard : public Window {
public:
    explicit OutageDashboard(Window * parent);

private:
    void load();
    void fill();
    void saveCsv();
    void closeEventCustom() override { closed = true; }
    QComboBox * statePick{};
    QLineEdit * filter{};
    QLabel * totals{};
    QLabel * status{};
    QTabWidget * tabs{};
    QTableWidget * counties{}, * states{}, * utilities{}, * coverage{};
    std::shared_ptr<const OdinOutages::Snapshot> snapshot;
    std::shared_ptr<const CountyShapes::Set> shapes;
    int generation{0};
    bool closed{false};
};

#endif  // OUTAGEDASHBOARD_H
