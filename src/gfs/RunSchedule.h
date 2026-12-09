// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#ifndef RUNSCHEDULE_H
#define RUNSCHEDULE_H

#include <map>
#include <string>
#include <vector>

// When a model's runs appear on its server, learned from the servers' own Last-Modified times of the probe file of past runs (an S3 bucket keeps days of them, so the first look has history).
// Each cycle hour has its own: GFS's 12Z run posts about 3 h 36 min after its time, HRRR's about 53 minutes, the blend's from 40 minutes to nearly two hours. Used to know when a run is due
// (a lookup before that finds nothing new) and when to ask often (from the typical time) and when more gently (past the late one: a run that is late is still coming).
namespace RunSchedule {
    struct Expected {
        int typical{-1};   // minutes after the run's time: the median of the runs seen (-1: nothing is known)
        int late{-1};      // the late end: the 90th percentile (a longer wait than this is a late run)
    };
    // the minutes between a run's time and its probe file appearing, for the runs recorded; "yyyyMMddHH" -> minutes. Kept in the data folder, the newest 48 of each model.
    void record(const std::string& model, const std::string& runId, int minutes);
    bool known(const std::string& model, const std::string& runId);
    // the typical and late times for a run at that hour of the day: from the runs of the same hour when there are three or more, else from all of the model's (-1 when fewer than three in all)
    Expected expected(const std::string& model, int cycleHour);
    // the statistics alone (for a test): the median and the 90th percentile of the minutes
    Expected of(std::vector<int> minutes);
    std::string file();
}

#endif  // RUNSCHEDULE_H
