// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#ifndef STATIONPLOT_H
#define STATIONPLOT_H

#include <vector>
#include <QByteArray>
#include <QImage>
#include "gfs/GfsChart.h"
#include "obs/SurfaceStation.h"

// The airports' reports on a chart of the surface analysis: each station's temperature over its dew point on a small dark plate, with its wind
// barb, and in the places no station reaches the chart's own wind as fainter barbs without a dot. Only as many stations as fit without touching:
// the coldest and the warmest first, then the busiest airports (an airport with a forecast before one without), one to a small cell so they
// spread over the map; each plate left of its dot, or right when the left has no room. Every size follows the text's (Options::textPx), so
// the same rules serve a home picture and a full window.
namespace StationPlot {
    struct Options {
        double textPx{11.0};          // the height of the digits' font, in the picture's pixels
        long validTime{0};            // the chart's valid time (seconds since 1970, UTC): a report further from it than `tolerance` is left out; 0 any
        int toleranceSeconds{75 * 60};
        bool fahrenheit{true};
        bool gridBarbs{true};         // the chart's wind where no station is
    };
    // on the picture whose probe is given (the picture may be the probe's at another size); the stations drawn
    int draw(QImage& image, const GfsChart::Probe& probe, const std::vector<SurfaceStation>& stations, const Options& options);
    // the same on a PNG, made again as a PNG (empty bytes when the picture could not be read)
    QByteArray drawOnPng(const QByteArray& png, const GfsChart::Probe& probe, const std::vector<SurfaceStation>& stations, const Options& options, int * drawn = nullptr);
}

#endif  // STATIONPLOT_H
