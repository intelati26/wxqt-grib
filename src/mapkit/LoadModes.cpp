// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

// wxqt - see LoadModes.h.

#include "mapkit/LoadModes.h"
#include <algorithm>

std::vector<LoadModes::Frame> LoadModes::frames(Mode mode, const QDateTime& newest, int stepHours, const std::function<std::vector<int>(const QDateTime&)>& hoursOf, const QDateTime& valid, int count) {
    std::vector<Frame> out;
    if ((mode != Dprog && mode != Analyses) || !newest.isValid() || stepHours < 1 || (mode == Dprog && !valid.isValid())) {
        return out;
    }
    // (at most four days of hourly runs looked at: a valid time far ahead is reached by few of them)
    for (int i = 0; i < 96 && static_cast<int>(out.size()) < count; i++) {
        const auto run = newest.addSecs(-3600LL * stepHours * i);
        const long long seconds = mode == Dprog ? run.secsTo(valid) : 0;
        if (seconds < 0 || seconds % 3600 != 0) {
            continue;
        }
        const int hour = static_cast<int>(seconds / 3600);
        const auto hours = hoursOf(run);
        if (std::find(hours.begin(), hours.end(), hour) != hours.end()) {
            out.push_back({run, hour});
        }
    }
    std::reverse(out.begin(), out.end());
    return out;
}
