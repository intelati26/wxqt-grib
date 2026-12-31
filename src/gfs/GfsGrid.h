// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#ifndef GFSGRID_H
#define GFSGRID_H

#include <string>
#include <functional>
#include <vector>

// The numerical half of the GFS charts, with no Qt: the GRIB index lines, a regular latitude / longitude grid with sampling and derived fields, and contour lines.
namespace GfsGrid {
    struct IdxRecord {
        int number{0};
        std::string date;           // the idx line's d= ("2026101000"): for an index of many times (the CFS monthly files)
        int band{1};                // a message holds more than one field (the CFS files put U and V in one: "172.1", "172.2"): the field's place in it
        long long start{0};
        long long end{-1};          // the byte before the next record (-1 for the last one: to the end of the file)
        std::string variable;       // "HGT"
        std::string level;          // "500 mb"
        std::string forecast;       // "anl", "6 hour fcst", "0-6 hour acc fcst"
        std::string detail;         // what follows (the blend's "prob >0.254", "50% level", "ens std dev"); empty for the plain field
        std::string codes;          // the record is a class field read as a yes or no: the codes of its values that count as yes, "1,11" (the IFS's precipitation type is one field of codes; the flags of rain, snow ... are made of it)
        std::string more;           // the field after that (the RRFS's "aerosol_size <2.5e-06"): a want's detail "<detail>|<more>" asks for both
    };
    // "12:5483620:d=2026100800:HGT:500 mb:6 hour fcst:" per line
    std::vector<IdxRecord> parseIdx(const std::string& text);
    // An ECMWF open data index (one JSON object per line: param, levtype, levelist, step, _offset, _length) as the records of NOAA's own: the same names (HGT, TMP, UGRD ... "500 mb",
    // "2 m above ground") so the charts made for the GFS read it unchanged. A field the charts have no name for is left out. `member` picks an ensemble member's records ("" the plain field).
    std::vector<IdxRecord> parseEcmwfIndex(const std::string& text, const std::string& member = "");
    // the first record of that variable at that level ("TMP", "2 m above ground"); forecast, if given, must match too (a trailing * matches a start: "0-*")
    // `detail` must match exactly: "" asks for the plain field and never the percentile, probability or spread records that share its name
    const IdxRecord * find(const std::vector<IdxRecord>& records, const std::string& variable, const std::string& level, const std::string& forecast = "", const std::string& detail = "", const std::string& date = "");

    // Values at cell centers on a regular grid, row 0 = the northernmost, column 0 = lon0. Longitudes wrap when the grid spans the globe.
    struct Grid {
        int columns{0};
        int rows{0};
        double lon0{0.0};     // degrees east of the first column
        double lat0{90.0};    // latitude of the first row
        double step{0.25};    // degrees, both ways
        std::vector<float> values;
        std::string run;      // the run it was read from, "MM-DD HHz", for a field of another model on a chart (the key names it); empty otherwise

        bool empty() const { return values.empty(); }
        bool global() const { return columns * step > 359.0; }
        float at(int column, int row) const { return values[static_cast<size_t>(row) * static_cast<size_t>(columns) + static_cast<size_t>(column)]; }
        // bilinear; NaN outside the grid (north or south of its rows, or off the edge of a regional grid)
        float sample(double lon, double lat) const;
        // Catmull-Rom (bicubic) through the cell centers: smooth where bilinear shows its facets, for a coarse grid spread over a fine one. Rows past the first or last repeat them.
        float sampleCubic(double lon, double lat) const;
    };

    // rows 0..rows-1 handed out in bands to a few threads (one when `cells` is small): `band(from, to)` must write only to its own rows
    void forRows(int rows, size_t cells, const std::function<void(int from, int to)>& band);
    // the points 0..cells-1 the same way, in bands of 4096: a loop over the points of a grid that writes only its own points
    void forPoints(size_t cells, const std::function<void(size_t from, size_t to)>& band);
    // `in` taken at every point of `shape`'s grid (bilinear, Grid::sample), the rows shared out over several threads: the same values as a loop over sample(); `shape`'s own values are not read
    Grid sampledOnto(const Grid& in, const Grid& shape);
    // speed = sqrt(u^2 + v^2); the same grid for both inputs is required
    Grid speed(const Grid& u, const Grid& v);
    // relative vorticity dv/dx - du/dy on the sphere, in 1/s (the poles' rows are left NaN)
    Grid vorticity(const Grid& u, const Grid& v);
    // horizontal divergence du/dx + dv/dy on the sphere, in 1/s (the poles' rows are left NaN)
    Grid divergence(const Grid& u, const Grid& v);
    // the gradient of a field on the sphere, per meter: east (dx) and north (dy), centred differences (one-sided at a regional grid's edge); NaN within about a degree of a pole
    void gradient(const Grid& f, Grid& dx, Grid& dy);
    // the velocity potential chi (m2/s) of a divergence field (1/s): the solution of laplacian(chi) = divergence on a global grid (exact: zonal wavenumbers, a tridiagonal system in latitude for each); its gradient is the
    // irrotational (divergent) wind. A grid that is not global gets an empty one.
    Grid velocityPotential(const Grid& divergence, int iterations = 1500);
    // model minus a coarser reference field (a climatology), the reference taken smoothly at each model cell; NaN where either is missing
    Grid anomaly(const Grid& model, const Grid& reference);
    // a - b
    Grid difference(const Grid& a, const Grid& b);
    // Is this value a file's way to write "no data" for this field, besides GRIB's own missing value? The GFS family's snow depth is 9999 (meters) over water. By the field and not the model,
    // since 9999 is a real value of others (the height of 300 mb, in meters). The value is as the file has it, before any scale.
    bool noData(const std::string& variable, float value);
    // out = in * scale + offset
    Grid scaled(const Grid& in, double scale, double offset = 0.0);
    // The part of a grid that a view shows (with a cell of margin), as a regional grid of the same spacing: what a hover read-out keeps of a field, a few per cent of a global grid
    // A global grid whose first and last columns have no value (a model's own grid warped onto -180..180 leaves a strip of a few tenths of a degree at the date line): the gap, up to 2 degrees,
    // is filled by interpolating across the wrap, row by row
    void closeWrapGap(Grid& g);
    Grid cropped(const Grid& in, double west, double south, double east, double north);
    // The grid block-averaged by the smallest whole number that leaves it at most `maxCells` (as it is when it already is): for a hover read-out, which needs a value near a point, not every cell
    Grid reducedTo(const Grid& in, size_t maxCells);
    // A fine grid (3 km: 3 million cells) block-averaged by a whole number so it has at most about `maxCells`, for drawing lines: contouring every level over all of it costs seconds, and the lines
    // of a field that is smooth at the scale of the picture are smoother from the average. A grid under `maxCells` or already coarser than 0.1 degree is returned as it is.
    Grid reducedForLines(const Grid& in, size_t maxCells = 600000);
    Grid blockAverage(const Grid& in, int factor);   // each factor x factor block of points averaged (a block mostly over the edge of the data stays empty)
    // the same grid, smoothed by a 3 x 3 average repeated passes times
    Grid smoothed(const Grid& in, int passes);

    struct Point {
        double lon;
        double lat;
    };
    using Line = std::vector<Point>;
    // Lines of equal value inside west..east / south..north (west < east; longitudes may be given beyond 180). Segments are joined into lines; a closed line repeats its first point.
    std::vector<Line> contour(const Grid& grid, double level, double west, double south, double east, double north);

    struct Extreme {
        double lon;
        double lat;
        float value;
        bool high;
    };
    // The highs and lows of a field (pressure): a cell that is the extreme of everything within radius degrees, inside the box
    std::vector<Extreme> extremes(const Grid& grid, double radius, double west, double south, double east, double north);
}

#endif  // GFSGRID_H
