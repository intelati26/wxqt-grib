// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#ifndef GFS_GRIBDECODE_H
#define GFS_GRIBDECODE_H

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>
#include "gfs/GfsGrid.h"

// (Also: DWD's ICON, grid template 3.101 with CCSDS packing 5.42, unpacked with the vendored libaec decoder in src/external/aec.)
// A GRIB2 reader of one message (from simplemodelviewer's core): a Lambert conformal grid with one standard parallel (grid template 3.30) or a regular latitude / longitude grid (3.0, GFS), and simple (5.0) or
// complex packing, with or without spatial differencing (5.2 / 5.3). Anything else is refused with a message.
namespace Grib {
    struct Info {
        int columns = 0, rows = 0;
        double parallel = 0, centralMeridian = 0;       // degrees (west-negative longitude)
        double radius = 6371229.0;                      // sphere, meters
        double cellMeters = 0;
        double firstX = 0, firstY = 0;                  // projected position of the south-west cell's center
        bool latLon = false;                            // a regular latitude / longitude grid (GFS) instead of a Lambert one
        double southLat = 0, westLon = 0, dLat = 0, dLon = 0;   // its south-west cell's center and its spacing, degrees (west-negative longitude; a global grid starts at -180)
        int64_t referenceTime = 0;                      // the run's time (section 1), epoch seconds
        int forecastHours = 0;                          // octet 19-22 of section 4 (when the unit is hours), else 0
        int discipline = -1;                            // section 0
        int productTemplate = -1, derived = -1;         // section 4's template, and for a derived forecast (4.2, 4.12) its kind (mean, spread...)
        int category = -1, number = -1;                 // parameter category / number (section 4)
        int levelType = -1;                             // type of the first fixed surface: 100 isobaric (value in Pa), 103 height above ground (m), 101 mean sea level, 1 surface, 200 whole atmosphere
        int levelValue = 0;                             // its value, in the unit of that type
        bool unstructured = false;                      // grid template 3.101 (DWD's ICON triangular grid): `out` of decode() is the field's values point by point (see IconGrid), not rows and columns
        int64_t valuesDecoded = 0;                      // how many of the message's values were decoded (all, unless [partial] was asked and the data stops short)
    };

    // decodes the first message of [data, data + size) into floats, row 0 = south, columns west to east, NaN where the message has no value
    // With [partial], a message cut off after its group tables is decoded as far as the bytes go (whole groups, in scan order: the top rows of a GFS field);
    // the cells after that are NaN and Info::valuesDecoded says how many values there are. Complex packing only.
    bool decode(const uint8_t * data, size_t size, std::vector<float>& out, Info& info, std::string& error, bool partial = false);

    // A decoded Lambert field (`values` as decode() lays them out) on a latitude / longitude grid, the way `gdalwarp -t_srs EPSG:4326 -r bilinear -te west south east north -tr step step`
    // makes it: the same columns and rows (row 0 the northernmost), the four neighbors weighed the same way, a neighbor off the grid or without a value left out and the rest weighed up, NaN
    // where the point is off the source grid or the cell it is in has no value. The projection is worked out exactly at every 8th point each way and in between from those (GDAL does the same along its rows).
    // `missing`: a value that counts as no value as well as NaN (GDAL's 9999 for GRIB), NaN for none. false: not a Lambert field.
    // what GDAL's GRIB reader does to the field's values, which the charts were made for: 1 it gives a field in kelvin in degrees Celsius (273.15 less), 0 it gives the values as they are,
    // -1 not known (a field of a kind not checked against GDAL: read it with GDAL)
    int gdalUnits(const Info& info);
    // the same for a field on an unstructured grid, which GDAL cannot read at all: 1 kelvin to degrees Celsius (temperatures), 0 as it is
    int unstructuredUnits(const Info& info);

    bool toLatLon(const Info& info, const std::vector<float>& values, double west, double south, double east, double north, double step, float missing, GfsGrid::Grid& out);
}

#endif
