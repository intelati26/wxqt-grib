// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#ifndef UTILITYBUFKIT_H
#define UTILITYBUFKIT_H

#include <cmath>
#include <map>
#include <set>
#include <string>
#include <vector>
#include "sounding/SoundingProfile.h"

// BUFKIT model sounding files: one small text file per station and run holding every forecast hour of the model's column
// (Penn State's feed: https://www.meteo.psu.edu/bufkit/data/<MODEL>/<cycle>/<model>_<station>.buf, about 0.4 MB for RRFS).
namespace UtilityBufkit {
    struct Station {
        std::string id;   // "KSGF"
        double latitude{0.0};
        double longitude{0.0};
    };
    // the stations of the Penn State RRFS feed (about 1500 airports and sounding sites, from its site map)
    const std::vector<Station>& stations();
    // the station of each NWS forecast office (its own airport when the feed has it, else the nearest K station within about 0.3 degrees): these are the ones a national view shows first
    const std::set<std::string>& officeStations();
    // The surface part of the file, one row for each time. NaN where the file has none (the RRFS files carry no sea level pressure and no cloud).
    struct Surface {
        double pressure{std::nan("")};        // hPa, at the station
        double seaLevelPressure{std::nan("")};   // hPa; computed from the station's pressure, temperature and height where the file has none
        bool seaLevelComputed{false};
        double precipitation{std::nan("")};   // mm since the row before (an hour, or three far out in the GFS)
        double cloud{std::nan("")};           // percent: the most of the low, middle and high cloud
    };
    struct Run {
        std::string model;                     // "RRFS", "HRRR", "RAP", "NAM", "NAMNEST", "GFS"
        std::string station;                   // "KSGF"
        double latitude{0.0};
        double longitude{0.0};
        double elevation{0.0};                 // m
        std::string cycle;                     // "12": the run's hour (UTC)
        std::string runTime;                   // "261015/1200"
        std::vector<int> hours;                // forecast hour of each profile
        std::vector<std::string> validTimes;   // "261015/1800" per profile
        std::vector<SoundingProfile> profiles;
        std::map<std::string, Surface> surface;   // by valid time, as in validTimes (every hour of the file, in order)
        // the rain of the `hours` that end at a valid time, mm; NaN when the run does not hold the whole of them
        double precipitationTo(const std::string& validTime, int hours) const;
    };
    // the text of one BUFKIT file
    bool parse(const std::string& text, Run& out, std::string& error);
    // the newest run published for the station: the file of each of the most recent cycles is read and the later run kept
    // the runs the feed carries for the station, oldest first: the last run of each cycle's folder (every 6 hours), with the files kept from earlier reads (a cycle's folder is overwritten by its next
    // run, so what was read before is what lets the list reach back more than a day). For how a forecast of one valid time changes from run to run.
    bool fetchRuns(const std::string& model, const std::string& station, std::vector<Run>& out, std::string& error);
    bool fetchLatest(const std::string& model, const std::string& station, Run& out, std::string& error);
}

#endif  // UTILITYBUFKIT_H
