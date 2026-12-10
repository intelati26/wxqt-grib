// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#ifndef CHARTBENCH_H
#define CHARTBENCH_H

#include <string>
#include <vector>

// The chart benchmark (a development aid, WXQT_OPEN=chartbench:...): charts of each model and each kind of chart drawn the ways the program draws them, with the milliseconds of every stage,
// so the slow ones and what makes them slow can be read from one table.
//   For each model (its newest run) and, of its charts, the first `perGroup` of each group of the chart picker, at an hour near 24 that the chart has:
//     "first"   the Model Viewer's picture, the first time (it may fetch the data: the network's share is in "read data")
//     "viewer"  the same again (the data now on disk: the drawing alone)
//     "map"     the master map layer's picture of the same (bare, its lines and barbs handed over, no PNG)
//   one CSV row each: model, group, chart, hour, mode, ok, total ms, the stages' ms, the picture's size, the PNG's bytes, the error.
// A row already in the file is not done again (a run stopped part way goes on where it was).
namespace ChartBench {
    struct Plan {
        std::string out;                     // the CSV file
        std::vector<std::string> models;     // empty: every model that is not archived; "<model>=<chart>/<chart>": those charts of it only
        int perGroup{1};
        int hour{24};                        // the hour wanted (the chart's nearest hour is taken)
        std::string modes;                   // the modes drawn ("first,viewer": not the map's); empty: all three
        std::string runs;                    // a file of "<model> <yyyyMMddHH>": the run drawn for each model (one not in it: the newest, added to it)
        std::string pictures;                // a folder: each Model Viewer picture saved there as <model>_<chart>.png (a set to compare with another build's)
    };
    // blocking: call it from a thread; progress lines to stderr
    void run(const Plan& plan);
}

#endif  // CHARTBENCH_H
