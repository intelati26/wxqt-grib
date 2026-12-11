// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#ifndef TARREADER_H
#define TARREADER_H

#include <functional>
#include <string>
#include <QString>

// One member of a tar on a web server, by range: the entries' 512 byte headers are walked a file at a time (what was seen is kept in a small index file for the next ask), and only the
// bytes of the member wanted are fetched. NSSL posts each run as one tar of gzipped GRIB2 files, one an hour.
namespace TarReader {
    // The member `name` (compared by its file name, without the directories) of the tar at `url`, made into the file `path`: fetched by range and gunzipped when its name ends in ".gz", left
    // as it is when not. An existing file is kept. `indexPath` is where the walk's results are kept. false with the reason when the tar does not have it (yet) or cannot be read.
    // `expect` ("GRIB"): the first bytes the member must have once unpacked.
    // With `enough`, a GRIB member is read from its start only as far as is needed: the packed bytes are fetched a piece at a time (1 MB, then the whole of what is there again each time),
    // unpacked, cut after the last whole message and handed to `enough` as a file of their own (`path` with ".head<bytes>.grb2"); when it says true, that file is the answer (`used`) and the
    // rest is not fetched. What was fetched is kept (`path` with ".part"), so the next field of the hour starts from there. `used` is `path` once the whole member is there.
    // (An NSSL MPAS hour is 11 MB packed, 131 MB unpacked, from a server that sends about half a megabyte a second; its reflectivity is the second of 139 messages.)
    bool extract(const std::string& url, const std::string& name, const QString& indexPath, const QString& path, const std::string& expect, std::string& error,
                 const std::function<bool(const QString& part)>& enough = {}, QString * used = nullptr);
}

#endif  // TARREADER_H
