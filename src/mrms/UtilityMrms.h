// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#ifndef UTILITYMRMS_H
#define UTILITYMRMS_H

#include <limits>
#include <string>
#include <vector>
#include <QDateTime>
#include <QByteArray>
#include <QVector>
#include <QRgb>

using std::string;
using std::vector;

// NOAA's MRMS (Multi-Radar Multi-Sensor) CONUS products from https://mrms.ncep.noaa.gov/2D/: one small gzipped GRIB2
// per product and scan, about every two minutes, kept for about a day. GDAL decodes a scan to its native grid (no
// resampling); the MRMS viewer then looks each screen pixel up in that grid through the radar widget's own
// projection, so the detail stays at full resolution at any zoom. Every call blocks on the network and GDAL: use
// them off the UI thread. A failure comes back as a message, never silently.
namespace UtilityMrms {
    // the area MRMS CONUS products cover (degrees)
    constexpr double west = -130.0;
    constexpr double east = -60.0;
    constexpr double south = 20.0;
    constexpr double north = 55.0;

    struct Stop {
        double value;
        int r;
        int g;
        int b;
    };

    struct Product {
        string id;                 // the server's folder name, e.g. "MergedReflectivityQCComposite"
        string label;
        string units;
        double validMin;           // values below this are "nothing here" (transparent)
        double hi;                 // the top of the colour scale
        vector<Stop> stops;        // colour table, ascending by value (fractions 0..1 of the data range when autoRange)
        string group;              // heading in the product list
        double usFactor{1.0};      // native units -> US units (mm -> in, km -> kft, ...)
        string usUnits;            // "" = the same as the native units
        bool autoRange{false};     // no hand-set scale: the colours span each scan's own minimum and maximum
        bool banded{false};        // each stop's colour covers the range up to the next stop (no blending); below the first stop is transparent
        double floor{std::numeric_limits<double>::lowest()};   // the viewer's cutoff, native units: values under it are not drawn (the noise)
    };

    struct Scan {
        string file;               // MRMS_<product>_<level>_<yyyymmdd-hhmmss>.grib2.gz
        QDateTime utc;
        string url;                // where it is, when not in the product's folder of the NCEP server (the open data bucket)
    };

    // most products are on one grid: 7000 x 3500 cells of 0.01 degrees, north-up, from (west, north); a few (azimuthal
    // shear) are finer. Every scan carries its own geometry.
    struct Grid {
        int columns{7000};
        int rows{3500};
        double west{-130.0};
        double north{55.0};
        double cell{0.01};
    };

    // one decoded scan at the grid's full resolution: an 8-bit index per cell, 0 = nothing / transparent, i >= 1 is
    // the value validMin + (i - 1) * step. Kept zlib-compressed (most of a scan is empty), so a loop is cheap.
    struct Frame {
        QByteArray packed;
        Grid grid;
        double validMin{0.0};   // the value of index 1
        double step{1.0};
        QDateTime utc;
        QByteArray indices() const { return qUncompress(packed); }
        double valueAt(int index) const { return validMin + (index - 1) * step; }
    };

    // the hand-set products, then every other folder the server has (found once per session, generic colours)
    const vector<Product>& products();
    bool discoverMore(vector<Product>& out, string& error);
    // the hand-set products and what the server lists beyond them (`discovered`, from discoverMore), each in a group by the family of its name, the groups in the order of the menus
    vector<Product> groupedProducts(const vector<Product>& discovered);
    // value in the units shown: US (inches, kft) or the native metric ones
    double shown(const Product&, double value, bool us);
    string unitsShown(const Product&, bool us);
    // an equirectangular-in-Mercator picture of a latitude / longitude box from the newest scan of a product, with state
    // (and, in a small box, county) lines on a white background; `png` empty and `error` set on failure
    bool thumbnail(const Product&, double latSouth, double latNorth, double lonWest, double lonEast, int width, QByteArray& png, string& error);
    // the scans the server has for a product, oldest first
    bool scans(const Product&, vector<Scan>& out, string& error);
    // the newest scans of a product (one level folder, "00.00" ...) from NOAA's open data bucket on AWS (noaa-mrms-pds): the last half hour, oldest first
    bool scansAws(const Product&, const string& level, vector<Scan>& out, string& error);
    // the scans of the open data bucket from `minutesBefore` to `minutesAfter` of a time in the past (any day since the bucket began in 2020), oldest first
    bool scansAwsAt(const Product&, const string& level, const QDateTime& when, int minutesBefore, int minutesAfter, vector<Scan>& out, string& error);
    bool frame(const Product&, const Scan&, Frame& out, string& error);
    // the cutoff chosen for a product in the viewer (native units; the lowest double when there is none), kept between sessions
    double savedFloor(const string& id);
    void saveFloor(const string& id, double value);
    // the colour table of a scan at 256 entries (index 0 transparent, and every value under the product's floor)
    QVector<QRgb> colorTable(const Product&, const Frame&);
}

#endif  // UTILITYMRMS_H
