// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#ifndef GFSRAINCLIMATE_H
#define GFSRAINCLIMATE_H

// How much rain a day brings when it is a big one for the place and the time of year: the 90th, 95th and 99th percentile of the days that had rain (1 mm or more), for each 0.25 degree cell of the
// contiguous United States and each month, 1991-2020 (NOAA PSL's copy of the CPC gauge analysis; resourceCreation/createRainPercentiles.py makes the file, the program carries it).
class GfsRainClimate {
public:
    enum class Percentile { P90 = 0, P95 = 1, P99 = 2 };
    // the shared copy (the table is read once, 2.6 MB)
    static const GfsRainClimate& shared();
    // the rain (millimeters) of a day at that percentile of the wet days of the month (1-12) at the place; NaN outside the contiguous states, or where the place is too dry to say
    double mm(int month, Percentile percentile, double lon, double lat) const;
    bool loaded() const;

private:
    GfsRainClimate();
    struct Table;
    const Table * table;
};

#endif  // GFSRAINCLIMATE_H
