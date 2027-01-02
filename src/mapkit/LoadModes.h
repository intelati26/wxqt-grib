// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

// wxqt - which run and forecast hour each frame of a model chart is, as AWIPS's load modes.

#ifndef LOADMODES_H
#define LOADMODES_H

#include <functional>
#include <vector>
#include <QDateTime>

namespace LoadModes {

    enum Mode {
        Latest = 0,      // the chosen run, hour by hour
        Previous = 1,    // the run before it, hour by hour
        Dprog = 2,       // one valid time, each frame a newer run
        Analyses = 3     // the first hour of each run in turn
    };

    struct Frame {
        QDateTime run;     // UTC
        int hour{0};       // the forecast hour of that run
    };

    // The frames of Dprog and Analyses, oldest run first: runs `stepHours` apart back from `newest`, at most `count` of them. `hoursOf` gives the forecast hours a run has.
    // Dprog: the hour of each run that ends at `valid` (runs without it are passed over). Analyses: hour 0. Empty for the other modes.
    std::vector<Frame> frames(Mode mode, const QDateTime& newest, int stepHours, const std::function<std::vector<int>(const QDateTime&)>& hoursOf, const QDateTime& valid, int count = 12);

}

#endif  // LOADMODES_H
