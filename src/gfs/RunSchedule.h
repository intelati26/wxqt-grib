// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#ifndef RUNSCHEDULE_H
#define RUNSCHEDULE_H

#include <functional>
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
    // False when the runs on record show that the model makes none at that hour (RRFS's fields come every third hour of an hourly model file): on two days or more there is a run
    // within the three hours before it and one within the three after, and none at the hour itself. True until that is known.
    bool runsAt(const std::string& model, int cycleHour);
    // The run after the newest one there is: when its files usually appear and when it counts as late (15 minutes past the late end of what is usual). `run` 0: not known (no record of
    // the model's runs, or a newest run so old, over two days late, that the model has stopped). Times are seconds since 1970; cycleHours is the model's, newest the run's time.
    struct Next {
        long long run{0};
        long long expected{0};
        long long late{0};
        bool isLate(long long now) const { return run != 0 && now >= late; }
    };
    Next next(const std::string& model, int cycleHours, long long newest, long long now);
    // "18Z run in ~25 min (usually 2:00 PM)", "18Z run due any minute (usually 2:00 PM)", "18Z run late: nothing yet (due by 2:25 PM)"; empty when nothing is known. clock writes a time.
    std::string text(const Next&, long long now, const std::function<std::string(long long)>& clock);
    // the statistics alone (for a test): the median and the 90th percentile of the minutes
    Expected of(std::vector<int> minutes);
    std::string file();
}

#endif  // RUNSCHEDULE_H
