// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************
#include "gfs/GribDecode.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <set>
extern "C" {
#include "external/aec/libaec.h"
}

namespace Grib {
    namespace {
        bool unpack(const uint8_t * s5, size_t l5, const uint8_t * s6, size_t l6, const uint8_t * s7, size_t l7, int nx, int ny, int scan, std::vector<float>& out, std::string& error, bool partial, int64_t & decoded);
        bool decodeLatLon(const uint8_t * s3, size_t l3, const uint8_t * s5, size_t l5, const uint8_t * s6, size_t l6, const uint8_t * s7, size_t l7, std::vector<float>& out, Info& info, std::string& error, bool partial);
    }
    namespace {
        uint32_t be32(const uint8_t * p) { return (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) | (uint32_t(p[2]) << 8) | uint32_t(p[3]); }
        uint16_t be16(const uint8_t * p) { return static_cast<uint16_t>((p[0] << 8) | p[1]); }
        // GRIB2 signed integers are sign and magnitude
        int32_t sm32(const uint8_t * p) { const uint32_t v = be32(p); return (v & 0x80000000u) ? -static_cast<int32_t>(v & 0x7FFFFFFFu) : static_cast<int32_t>(v); }
        int sm16(const uint8_t * p) { const int v = be16(p); return (v & 0x8000) ? -(v & 0x7FFF) : v; }
        float ieee32(const uint8_t * p) { const uint32_t v = be32(p); float f; std::memcpy(&f, &v, 4); return f; }

        int64_t daysFromCivil(int y, int m, int d) {
            y -= m <= 2;
            const int64_t era = (y >= 0 ? y : y - 399) / 400;
            const int64_t yoe = y - era * 400;
            const int64_t doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
            const int64_t doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
            return era * 146097 + doe - 719468;
        }

        // reads big-endian bit fields from a byte range
        struct Bits {
            const uint8_t * p; size_t size; size_t bit = 0;
            bool ok = true;
            uint64_t read(int n) {
                if (n == 0) return 0;
                if (bit + n > size * 8) { ok = false; return 0; }
                uint64_t v = 0;
                int left = n;
                while (left > 0) {
                    const size_t byte = bit >> 3;
                    const int offset = static_cast<int>(bit & 7);
                    const int take = std::min(left, 8 - offset);
                    const unsigned chunk = (p[byte] >> (8 - offset - take)) & ((1u << take) - 1u);
                    v = (v << take) | chunk;
                    bit += take;
                    left -= take;
                }
                return v;
            }
            void align() { bit = (bit + 7) & ~size_t(7); }
        };

        // Unpacks sections 5-7 into floats laid out row 0 = south, columns west to east (whatever the scan order of the file was).
        bool unpack(const uint8_t * s5, size_t l5, const uint8_t * s6, size_t l6, const uint8_t * s7, size_t l7, int nx, int ny, int scan, std::vector<float>& out, std::string& error, bool partial, int64_t & decoded) {
        // ---- the packing (section 5) ----
        const uint32_t npoints = be32(s5 + 5);                         // the values stored (the grid's points that are in the bitmap)
        const int tmpl = be16(s5 + 9);
        if ((tmpl != 0 && tmpl != 2 && tmpl != 3) || l5 < 21) { error = "unsupported data packing (need 5.0, 5.2 or 5.3)"; return false; }
        const double reference = ieee32(s5 + 11);
        const int e = sm16(s5 + 15), d = sm16(s5 + 17);
        const int bitsPerValue = s5[19];
        const double scale = std::pow(2.0, e), decimal = std::pow(10.0, -d);
        // the value as GDAL's GRIB reader (g2clib) works it out, in single precision, so the two give the same floats
        const float refF = static_cast<float>(reference), scaleF = static_cast<float>(scale), decimalF = static_cast<float>(decimal);
        const auto valueOf = [&] (double x) { return static_cast<double>((static_cast<float>(x) * scaleF + refF) * decimalF); };

        // ---- the bitmap (section 6) ----
        const size_t cells = static_cast<size_t>(nx) * static_cast<size_t>(ny);
        std::vector<uint8_t> present;                                   // empty: every cell has a value
        if (l6 < 6) { error = "damaged GRIB bitmap section"; return false; }
        if (s6[5] == 0) {
            Bits b{s6 + 6, l6 - 6};
            present.assign(cells, 0);
            for (size_t i = 0; i < cells; i += 1) present[i] = static_cast<uint8_t>(b.read(1));
            if (!b.ok) { error = "damaged GRIB bitmap"; return false; }
        } else if (s6[5] != 255) { error = "unsupported bitmap indicator"; return false; }

        // ---- the data (section 7) ----
        const uint8_t * data7 = s7 + 5;
        const size_t size7 = l7 - 5;
        std::vector<double> values;                                     // the values stored, in order (NaN where the packing says missing)
        values.reserve(npoints);
        const double nan = std::numeric_limits<double>::quiet_NaN();
        if (tmpl == 0) {
            Bits b{data7, size7};
            for (uint32_t i = 0; i < npoints; i += 1) {
                if (partial && b.bit + static_cast<uint64_t>(bitsPerValue) > size7 * 8) break;
                const double x = bitsPerValue == 0 ? 0.0 : static_cast<double>(b.read(bitsPerValue));
                values.push_back(valueOf(x));
            }
            if (!b.ok) { error = "damaged GRIB data"; return false; }
        } else {
            if (l5 < 47) { error = "damaged GRIB packing section"; return false; }
            const int missing = s5[22];
            const uint32_t groups = be32(s5 + 31);
            const int groupWidthRef = s5[35], groupWidthBits = s5[36];
            const uint32_t groupLengthRef = be32(s5 + 37);
            const int groupLengthInc = s5[41];
            const uint32_t lastLength = be32(s5 + 42);
            const int groupLengthBits = s5[46];
            int order = 0, extra = 0;
            if (tmpl == 3) { if (l5 < 49) { error = "damaged GRIB packing section"; return false; } order = s5[47]; extra = s5[48]; }
            if (order > 2 || groups == 0 || groups > npoints + 1) { error = "unsupported spatial differencing"; return false; }

            Bits b{data7, size7};
            int64_t first[2] = {0, 0};
            int64_t minimum = 0;
            auto signedField = [&](int octets) -> int64_t {
                const int bits = octets * 8;
                const uint64_t sign = b.read(1);
                const int64_t mag = static_cast<int64_t>(b.read(bits - 1));
                return sign ? -mag : mag;
            };
            if (order > 0) {
                for (int k = 0; k < order; k += 1) first[k] = signedField(extra);
                minimum = signedField(extra);
            }
            std::vector<uint32_t> refs(groups), widths(groups), lengths(groups);
            for (uint32_t g = 0; g < groups; g += 1) refs[g] = static_cast<uint32_t>(b.read(bitsPerValue));
            b.align();
            for (uint32_t g = 0; g < groups; g += 1) widths[g] = static_cast<uint32_t>(b.read(groupWidthBits)) + groupWidthRef;
            b.align();
            for (uint32_t g = 0; g < groups; g += 1) lengths[g] = static_cast<uint32_t>(b.read(groupLengthBits)) * groupLengthInc + groupLengthRef;
            lengths[groups - 1] = lastLength;
            b.align();
            if (!b.ok) { error = "damaged GRIB group tables"; return false; }

            std::vector<int64_t> x;                                     // the integers of the groups; missing ones are flagged
            std::vector<uint8_t> gone;
            x.reserve(npoints);
            gone.reserve(npoints);
            const uint64_t refAllOnes = bitsPerValue >= 64 ? ~uint64_t(0) : ((uint64_t(1) << bitsPerValue) - 1);
            for (uint32_t g = 0; g < groups; g += 1) {
                const int w = static_cast<int>(widths[g]);
                if (w > 32) { error = "unsupported group width"; return false; }
                if (partial && w > 0 && b.bit + static_cast<uint64_t>(w) * lengths[g] > size7 * 8) break;       // the data stops inside this group: whole groups only
                const uint64_t allOnes = w == 0 ? 0 : ((uint64_t(1) << w) - 1);
                for (uint32_t i = 0; i < lengths[g]; i += 1) {
                    bool miss = false;
                    int64_t v;
                    if (w == 0) {
                        v = static_cast<int64_t>(refs[g]);
                        miss = (missing >= 1 && refs[g] == refAllOnes) || (missing == 2 && refs[g] == refAllOnes - 1);
                    } else {
                        const uint64_t raw = b.read(w);
                        v = static_cast<int64_t>(refs[g]) + static_cast<int64_t>(raw);
                        miss = (missing >= 1 && raw == allOnes) || (missing == 2 && raw == allOnes - 1);
                    }
                    x.push_back(v);
                    gone.push_back(miss ? 1 : 0);
                }
            }
            if (!b.ok) { error = "damaged GRIB data"; return false; }
            if (!partial && x.size() != npoints) { error = "the GRIB group lengths do not add up to the point count"; return false; }

            // undo the spatial differencing over the values that are there
            if (order > 0) {
                int64_t prev1 = 0, prev2 = 0;                           // the last and the one before
                int count = 0;
                for (size_t i = 0; i < x.size(); i += 1) {
                    if (gone[i]) continue;
                    int64_t v;
                    if (count < order) v = first[count];
                    else if (order == 1) v = x[i] + minimum + prev1;
                    else v = x[i] + minimum + 2 * prev1 - prev2;
                    x[i] = v;
                    prev2 = prev1; prev1 = v;
                    count += 1;
                }
            }
            for (size_t i = 0; i < x.size(); i += 1) values.push_back(gone[i] ? nan : valueOf(static_cast<double>(x[i])));
        }
        if (!partial && values.size() != npoints) { error = "the GRIB value count does not match"; return false; }
        decoded = static_cast<int64_t>(values.size());

        // ---- lay the values out: row 0 = south, columns west to east ----
        const bool iNegative = (scan & 0x80) != 0, jPositive = (scan & 0x40) != 0, jConsecutive = (scan & 0x20) != 0, alternate = (scan & 0x10) != 0;
        if (alternate && jConsecutive) { error = "unsupported scanning mode"; return false; }
        out.assign(cells, std::numeric_limits<float>::quiet_NaN());
        size_t next = 0;
        for (size_t k = 0; k < cells; k += 1) {
            if (!present.empty() && !present[k]) continue;
            if (next >= values.size()) {
                if (partial) break;                                  // the cells after the last decoded value stay NaN
                error = "the GRIB bitmap has more points than values"; return false;
            }
            const double v = values[next++];
            // k is the position in the file's scan order
            size_t a = jConsecutive ? k / ny : k % nx;                  // the i index along the scan (before direction)
            const size_t b2 = jConsecutive ? k % ny : k / nx;           // the j index
            if (alternate && (b2 & 1)) a = static_cast<size_t>(nx) - 1 - a;      // every other row runs the other way
            const size_t col = iNegative ? static_cast<size_t>(nx) - 1 - a : a;
            const size_t row = jPositive ? b2 : static_cast<size_t>(ny) - 1 - b2;
            out[row * nx + col] = static_cast<float>(v);
        }
            return true;
        }

        // Grid template 3.0: a regular latitude / longitude grid (GFS, 0.25 degrees, 1440 x 721). A grid around the whole globe is rolled to start at -180 degrees.
        bool decodeLatLon(const uint8_t * s3, size_t l3, const uint8_t * s5, size_t l5, const uint8_t * s6, size_t l6, const uint8_t * s7, size_t l7, std::vector<float>& out, Info& info, std::string& error, bool partial) {
            if (l3 < 72) { error = "damaged GRIB grid section"; return false; }
            const int nx = static_cast<int>(be32(s3 + 30)), ny = static_cast<int>(be32(s3 + 34));
            if (nx <= 0 || ny <= 0 || static_cast<int64_t>(nx) * ny > 60000000) { error = "unreasonable GRIB grid size"; return false; }
            if (be32(s3 + 6) != static_cast<uint32_t>(nx) * static_cast<uint32_t>(ny)) { error = "the grid size does not match its point count"; return false; }
            const double la1 = sm32(s3 + 46) * 1e-6, lo1 = be32(s3 + 50) * 1e-6, la2 = sm32(s3 + 55) * 1e-6, lo2 = be32(s3 + 59) * 1e-6;
            const double di = be32(s3 + 63) * 1e-6, dj = be32(s3 + 67) * 1e-6;
            const int scan = s3[71];
            if (di <= 0 || dj <= 0) { error = "unsupported grid spacing"; return false; }
            int64_t decoded = 0;
            if (!unpack(s5, l5, s6, l6, s7, l7, nx, ny, scan, out, error, partial, decoded)) return false;
            info.valuesDecoded = decoded;
            const bool iNegative = (scan & 0x80) != 0;
            double west = iNegative ? lo2 : lo1;
            if (west >= 180.0) west -= 360.0;
            const double south = std::min(la1, la2);
            if (nx * di >= 359.9) {                              // all the way around: start at -180, so a longitude is its column whatever the file's start
                const int shift = ((static_cast<int>(std::lround((west + 180.0) / di)) % nx) + nx) % nx;
                if (shift != 0) {
                    std::vector<float> rolled(out.size());
                    for (int r = 0; r < ny; r += 1)
                        for (int c = 0; c < nx; c += 1) rolled[static_cast<size_t>(r) * nx + (c + shift) % nx] = out[static_cast<size_t>(r) * nx + c];
                    out.swap(rolled);
                }
                west = -180.0;
            }
            info.columns = nx; info.rows = ny;
            info.latLon = true;
            info.southLat = south; info.westLon = west; info.dLat = dj; info.dLon = di;
            info.cellMeters = di * 111195.0;
            return true;
        }
    }

    // Grid template 3.101 (a general unstructured grid: octets 7-10 the number of points) with simple (5.0) or CCSDS (5.42, libaec) packing and no bitmap: the values in the grid's own order
    static bool unpackUnstructured(const uint8_t * s3, size_t l3, const uint8_t * s5, size_t l5, const uint8_t * s6, size_t l6, const uint8_t * s7, size_t l7, std::vector<float>& out, Info& info, std::string& error) {
        if (l3 < 14 || l5 < 21 || l6 < 6 || l7 < 6) { error = "damaged GRIB section"; return false; }
        const uint32_t points = be32(s3 + 6);
        const uint32_t stored = be32(s5 + 5);
        const int tmpl = be16(s5 + 9);
        const bool bitmap = s6[5] == 0;   // (a bitmap says which of the points have a value: the others are missing)
        if ((s6[5] != 255 && !bitmap) || (!bitmap && stored != points) || stored > points) { error = "unsupported bitmap on an unstructured grid"; return false; }
        if (points == 0 || points > 100000000) { error = "unreasonable GRIB grid size"; return false; }
        const float reference = ieee32(s5 + 11);
        const int e = sm16(s5 + 15), d = sm16(s5 + 17);
        const int bits = s5[19];
        const float scale = static_cast<float>(std::pow(2.0, e)), decimal = static_cast<float>(std::pow(10.0, -d));
        const uint8_t * data = s7 + 5;
        const size_t size = l7 - 5;
        out.assign(stored, std::numeric_limits<float>::quiet_NaN());
        if (tmpl == 0) {
            Bits b{data, size};
            for (uint32_t i = 0; i < stored; i++) {
                const double x = bits == 0 ? 0.0 : static_cast<double>(b.read(bits));
                out[i] = (static_cast<float>(x) * scale + reference) * decimal;
            }
            if (!b.ok) { error = "damaged GRIB data"; return false; }
        } else if (tmpl == 42) {
            if (l5 < 25 || bits < 1 || bits > 32) { error = "damaged CCSDS packing section"; return false; }
            aec_stream strm{};
            strm.bits_per_sample = static_cast<unsigned>(bits);
            strm.block_size = s5[22];
            strm.rsi = be16(s5 + 23);
            strm.flags = s5[21];
            const size_t bytes = bits <= 8 ? 1 : bits <= 16 ? 2 : bits <= 24 ? ((strm.flags & AEC_DATA_3BYTE) ? 3 : 4) : 4;
            std::vector<uint8_t> raw(static_cast<size_t>(stored) * bytes);
            strm.next_in = data;
            strm.avail_in = size;
            strm.next_out = raw.data();
            strm.avail_out = raw.size();
            if (aec_buffer_decode(&strm) != AEC_OK || strm.total_out < raw.size()) { error = "damaged CCSDS data"; return false; }
            const bool msb = (strm.flags & AEC_DATA_MSB) != 0;
            for (uint32_t i = 0; i < stored; i++) {
                uint32_t x = 0;
                for (size_t k = 0; k < bytes; k++) {
                    x |= static_cast<uint32_t>(raw[i * bytes + k]) << (8 * (msb ? bytes - 1 - k : k));
                }
                out[i] = (static_cast<float>(x) * scale + reference) * decimal;
            }
        } else {
            error = "unsupported data packing on an unstructured grid (need 5.0 or 5.42)";
            return false;
        }
        if (bitmap) {   // the values go to the points the bitmap marks
            if (l6 < 6 + (static_cast<size_t>(points) + 7) / 8) { error = "damaged GRIB bitmap"; return false; }
            std::vector<float> full(points, std::numeric_limits<float>::quiet_NaN());
            size_t next = 0;
            for (uint32_t i = 0; i < points; i++) {
                if ((s6[6 + i / 8] >> (7 - i % 8)) & 1) {
                    if (next >= out.size()) { error = "the GRIB bitmap has more points than values"; return false; }
                    full[i] = out[next++];
                }
            }
            out = std::move(full);
        }
        info.columns = static_cast<int>(points);
        info.rows = 1;
        info.valuesDecoded = points;
        return true;
    }

    bool decode(const uint8_t * data, size_t size, std::vector<float>& out, Info& info, std::string& error, bool partial) {
        if (size < 20 || std::memcmp(data, "GRIB", 4) != 0) { error = "not a GRIB message"; return false; }
        if (data[7] != 2) { error = "not GRIB edition 2"; return false; }
        info.discipline = data[6];
        uint64_t total = 0;
        for (int i = 8; i < 16; i += 1) total = (total << 8) | data[i];
        const size_t end = std::min<uint64_t>(total, size);

        const uint8_t * s3 = nullptr; size_t l3 = 0;
        const uint8_t * s5 = nullptr; size_t l5 = 0;
        const uint8_t * s6 = nullptr; size_t l6 = 0;
        const uint8_t * s7 = nullptr; size_t l7 = 0;
        size_t pos = 16;
        int fields = 0;
        while (pos + 5 <= end) {
            if (std::memcmp(data + pos, "7777", 4) == 0) break;
            size_t length = be32(data + pos);
            const int section = data[pos + 4];
            if (partial && section == 7 && pos + 5 <= end && pos + length > end) length = end - pos;        // cut off: what there is of the data
            if (length < 5 || pos + length > end) { error = "damaged GRIB section"; return false; }
            const uint8_t * s = data + pos;
            switch (section) {
                case 1:
                    if (length >= 19) info.referenceTime = daysFromCivil(be16(s + 12), s[14], s[15]) * 86400LL + s[16] * 3600 + s[17] * 60 + s[18];
                    break;
                case 3: s3 = s; l3 = length; break;
                case 4:
                    fields += 1;
                    if (length >= 28) {
                        info.category = s[9]; info.number = s[10];
                        info.productTemplate = be16(s + 7);
                        if ((info.productTemplate == 2 || info.productTemplate == 12) && length >= 35) info.derived = s[34];
                        if (length >= 28 && s[22] != 255) {
                            info.levelType = s[22];
                            info.levelValue = static_cast<int>(std::lround(be32(s + 24) * std::pow(10.0, -static_cast<int>(static_cast<int8_t>(s[23])))));
                        }
                        if (s[17] == 1) info.forecastHours = static_cast<int>(be32(s + 18));
                    }
                    break;
                case 5: s5 = s; l5 = length; break;
                case 6: s6 = s; l6 = length; break;
                case 7: s7 = s; l7 = length; break;
                default: break;
            }
            pos += length;
        }
        if (!s3 || !s5 || !s6 || !s7) { error = "the GRIB message is missing a section"; return false; }
        if (fields > 1) { error = "a message of several fields"; return false; }

        // ---- the grid (section 3) ----
        const int gridTemplate = l3 >= 14 ? be16(s3 + 12) : -1;
        if (gridTemplate == 101) {   // DWD's ICON: the values of the points, in the order of the grid's coordinate files
            info.unstructured = true;
            return unpackUnstructured(s3, l3, s5, l5, s6, l6, s7, l7, out, info, error);
        }
        if (gridTemplate == 0) return decodeLatLon(s3, l3, s5, l5, s6, l6, s7, l7, out, info, error, partial);
        if (l3 < 81 || gridTemplate != 30) { error = "unsupported grid template (need Lambert conformal 3.30 or latitude / longitude 3.0)"; return false; }
        const int shape = s3[14];
        double radius = 6371229.0;
        if (shape == 0) radius = 6367470.0;
        else if (shape == 1) radius = be32(s3 + 16) / std::pow(10.0, s3[15]);
        else if (shape == 6) radius = 6371229.0;
        else { error = "unsupported earth shape (need a sphere)"; return false; }
        const int nx = static_cast<int>(be32(s3 + 30)), ny = static_cast<int>(be32(s3 + 34));
        if (nx <= 0 || ny <= 0 || static_cast<int64_t>(nx) * ny > 60000000) { error = "unreasonable GRIB grid size"; return false; }
        const double la1 = sm32(s3 + 38) * 1e-6, lo1 = be32(s3 + 42) * 1e-6;
        const double lov = be32(s3 + 51) * 1e-6;
        const double dx = be32(s3 + 55) * 1e-3, dy = be32(s3 + 59) * 1e-3;
        const int scan = s3[64];
        const double latin1 = sm32(s3 + 65) * 1e-6, latin2 = sm32(s3 + 69) * 1e-6;
        if (std::fabs(latin1 - latin2) > 1e-6) { error = "unsupported projection (two different standard parallels)"; return false; }
        if (std::fabs(dx - dy) > 1.0 || dx <= 0) { error = "unsupported grid spacing (need square cells)"; return false; }
        if (be32(s3 + 6) != static_cast<uint32_t>(nx) * static_cast<uint32_t>(ny)) { error = "the grid size does not match its point count"; return false; }

        const double pi = 3.14159265358979323846;
        const double lovWest = (lov > 180.0) ? lov - 360.0 : lov;
        const double lo1West = (lo1 > 180.0) ? lo1 - 360.0 : lo1;
        const double phi1 = latin1 * pi / 180.0;
        const double n = std::sin(phi1);
        const double f = std::cos(phi1) * std::pow(std::tan(pi / 4.0 + phi1 / 2.0), n) / n;
        auto rho = [&](double phi) { return radius * f / std::pow(std::tan(pi / 4.0 + phi / 2.0), n); };
        const double rho0 = rho(phi1);
        double dl = (lo1West - lovWest) * pi / 180.0;
        dl = std::fmod(dl + 3.0 * pi, 2.0 * pi) - pi;
        const double r1 = rho(la1 * pi / 180.0);
        const double firstX = r1 * std::sin(n * dl);
        const double firstY = rho0 - r1 * std::cos(n * dl);

        int64_t decoded = 0;
        if (!unpack(s5, l5, s6, l6, s7, l7, nx, ny, scan, out, error, partial, decoded)) return false;
        info.valuesDecoded = decoded;
        const bool iNegative = (scan & 0x80) != 0, jPositive = (scan & 0x40) != 0;
        info.columns = nx; info.rows = ny;
        info.parallel = latin1; info.centralMeridian = lovWest; info.radius = radius; info.cellMeters = dx;
        info.firstX = firstX; info.firstY = firstY;
        // the grid is aligned with the projection's axes: when the file starts at the east or north edge, the south-west cell is the rest of the row / column away
        if (iNegative) info.firstX = firstX - (nx - 1) * dx;
        if (!jPositive) info.firstY = firstY - (ny - 1) * dy;
        return true;
    }

    bool toLatLon(const Info& info, const std::vector<float>& values, double west, double south, double east, double north, double step, float missing, GfsGrid::Grid& out) {
        if (info.latLon || info.columns <= 0 || info.rows <= 0 || info.cellMeters <= 0 || values.size() != static_cast<size_t>(info.columns) * static_cast<size_t>(info.rows) || step <= 0) {
            return false;
        }
        const int columns = static_cast<int>((east - west) / step + 0.5), rows = static_cast<int>((north - south) / step + 0.5);
        if (columns <= 0 || rows <= 0) {
            return false;
        }
        const double pi = 3.14159265358979323846, degree = pi / 180.0;
        const double phi1 = info.parallel * degree;
        const double n = std::sin(phi1);
        const double f = std::cos(phi1) * std::pow(std::tan(pi / 4.0 + phi1 / 2.0), n) / n;
        const double rho0 = info.radius * f / std::pow(std::tan(pi / 4.0 + phi1 / 2.0), n);
        // a point's place in the source as GDAL counts it: x from the west edge, y from the north edge, in cells (a cell's center at .5)
        const int nx = info.columns, ny = info.rows;
        const auto place = [&] (double lon, double lat, double& x, double& y) {
            const double rho = info.radius * f / std::pow(std::tan(pi / 4.0 + lat * degree / 2.0), n);
            double dl = (lon - info.centralMeridian) * degree;
            dl = std::fmod(dl + 3.0 * pi, 2.0 * pi) - pi;
            const double px = rho * std::sin(n * dl), py = rho0 - rho * std::cos(n * dl);
            x = (px - info.firstX) / info.cellMeters + 0.5;
            y = static_cast<double>(ny) - 0.5 - (py - info.firstY) / info.cellMeters;
        };
        constexpr int every = 8;
        const int knotColumns = (columns - 1) / every + 2, knotRows = (rows - 1) / every + 2;
        std::vector<double> knotX(static_cast<size_t>(knotColumns) * knotRows), knotY(knotX.size());
        const auto knotAt = [&] (int k, int last) { return std::min(k * every, last); };
        for (int kr = 0; kr < knotRows; kr++) {
            const double lat = north - (knotAt(kr, rows - 1) + 0.5) * step;
            for (int kc = 0; kc < knotColumns; kc++) {
                const double lon = west + (knotAt(kc, columns - 1) + 0.5) * step;
                place(lon, lat, knotX[static_cast<size_t>(kr) * knotColumns + kc], knotY[static_cast<size_t>(kr) * knotColumns + kc]);
            }
        }
        out.columns = columns;
        out.rows = rows;
        out.step = step;
        out.lon0 = west + step / 2.0;
        out.lat0 = north - step / 2.0;
        out.values.assign(static_cast<size_t>(columns) * rows, std::numeric_limits<float>::quiet_NaN());
        const bool hasMissing = !std::isnan(missing);
        const auto valueAt = [&] (int column, int gdalRow, double& v) {   // false: off the grid or no value
            if (column < 0 || column >= nx || gdalRow < 0 || gdalRow >= ny) {
                return false;
            }
            const float raw = values[static_cast<size_t>(ny - 1 - gdalRow) * nx + column];
            if (std::isnan(raw) || (hasMissing && raw == missing)) {
                return false;
            }
            v = raw;
            return true;
        };
        GfsGrid::forRows(rows, out.values.size(), [&] (int from, int to) {
            for (int r = from; r < to; r++) {
                const int kr = std::min(r / every, knotRows - 2);
                const int r0 = knotAt(kr, rows - 1), r1 = knotAt(kr + 1, rows - 1);
                const double tr = r1 > r0 ? static_cast<double>(r - r0) / (r1 - r0) : 0.0;
                for (int c = 0; c < columns; c++) {
                    const int kc = std::min(c / every, knotColumns - 2);
                    const int c0 = knotAt(kc, columns - 1), c1 = knotAt(kc + 1, columns - 1);
                    const double tc = c1 > c0 ? static_cast<double>(c - c0) / (c1 - c0) : 0.0;
                    const size_t a = static_cast<size_t>(kr) * knotColumns + kc, b = a + knotColumns;
                    const double x = (knotX[a] * (1 - tc) + knotX[a + 1] * tc) * (1 - tr) + (knotX[b] * (1 - tc) + knotX[b + 1] * tc) * tr;
                    const double y = (knotY[a] * (1 - tc) + knotY[a + 1] * tc) * (1 - tr) + (knotY[b] * (1 - tc) + knotY[b + 1] * tc) * tr;
                    if (!(x >= 0.0 && y >= 0.0 && x < nx && y < ny)) {
                        continue;
                    }
                    double v = 0.0;
                    if (!valueAt(static_cast<int>(x), static_cast<int>(y), v)) {   // (GDAL: the cell the point is in must have a value, whatever its neighbors)
                        continue;
                    }
                    const int ix = static_cast<int>(std::floor(x - 0.5)), iy = static_cast<int>(std::floor(y - 0.5));
                    const double rx = 1.5 - (x - ix), ry = 1.5 - (y - iy);   // the weight of the west column, of the north row
                    double sum = 0.0, weight = 0.0;
                    if (valueAt(ix, iy, v)) { sum += v * rx * ry; weight += rx * ry; }
                    if (valueAt(ix + 1, iy, v)) { sum += v * (1 - rx) * ry; weight += (1 - rx) * ry; }
                    if (valueAt(ix + 1, iy + 1, v)) { sum += v * (1 - rx) * (1 - ry); weight += (1 - rx) * (1 - ry); }
                    if (valueAt(ix, iy + 1, v)) { sum += v * rx * (1 - ry); weight += rx * (1 - ry); }
                    if (weight < 0.00001) {
                        continue;
                    }
                    out.values[static_cast<size_t>(r) * columns + c] = static_cast<float>(weight == 1.0 ? sum : sum / weight);
                }
            }
        });
        return true;
    }

    int unstructuredUnits(const Info& info) {
        return info.discipline == 0 && info.category == 0 && (info.number == 0 || info.number == 4 || info.number == 5 || info.number == 6 || info.number == 21) ? 1 : 0;   // (temperature, maximum, minimum, dew point and its relatives: as GDAL gives them)
    }

    int gdalUnits(const Info& info) {
        // checked against GDAL 3.13 on the HRRR, RRFS, REFS, NBM, GEFS, GFS and NAM fields kept in the cache: a field is "discipline.category.number/t<product template>.<derived kind>"
        static const std::set<std::string> kelvin{
        "0.0.0/t0.-1", "0.0.0/t1.-1", "0.0.0/t2.0", "0.0.0/t2.1", "0.0.21/t0.-1", "0.0.4/t8.-1", "0.0.6/t0.-1", "0.0.6/t2.0", "0.20.0/t46.-1"};
        static const std::set<std::string> asIs{
        "0.0.0/t2.2", "0.0.0/t5.-1", "0.1.1/t0.-1", "0.1.1/t1.-1", "0.1.1/t2.0", "0.1.1/t2.1", "0.1.11/t0.-1", "0.1.11/t1.-1", "0.1.11/t2.0", "0.1.19/t5.-1", "0.1.192/t0.-1",
        "0.1.192/t12.0", "0.1.193/t0.-1", "0.1.193/t12.0", "0.1.194/t0.-1", "0.1.194/t11.-1", "0.1.194/t12.0", "0.1.195/t0.-1", "0.1.195/t12.0", "0.1.233/t0.-1", "0.1.29/t10.-1",
        "0.1.29/t8.-1", "0.1.29/t9.-1", "0.1.3/t0.-1", "0.1.3/t2.0", "0.1.3/t2.2", "0.1.31/t8.-1", "0.1.33/t0.-1", "0.1.34/t0.-1", "0.1.35/t0.-1", "0.1.36/t0.-1", "0.1.39/t0.-1",
        "0.1.7/t0.-1", "0.1.8/t11.-1", "0.1.8/t12.0", "0.1.8/t12.1", "0.1.8/t12.2", "0.1.8/t8.-1", "0.1.8/t9.-1", "0.16.195/t0.-1", "0.16.196/t0.-1", "0.16.198/t8.-1",
        "0.16.3/t0.-1", "0.16.4/t0.-1", "0.16.5/t0.-1", "0.16.5/t1.-1", "0.17.192/t0.-1", "0.17.192/t8.-1", "0.19.0/t0.-1", "0.19.0/t5.-1", "0.19.2/t8.-1", "0.2.0/t0.-1",
        "0.2.1/t0.-1", "0.2.1/t2.1", "0.2.12/t8.-1", "0.2.15/t0.-1", "0.2.16/t0.-1", "0.2.2/t0.-1", "0.2.2/t1.-1", "0.2.2/t2.0", "0.2.2/t2.1", "0.2.2/t2.2", "0.2.22/t0.-1",
        "0.2.22/t1.-1", "0.2.220/t8.-1", "0.2.221/t8.-1", "0.2.222/t8.-1", "0.2.223/t8.-1", "0.2.3/t0.-1", "0.2.3/t1.-1", "0.2.3/t2.0", "0.2.3/t2.1", "0.2.3/t2.2", "0.2.8/t0.-1",
        "0.2.9/t0.-1", "0.20.0/t0.-1", "0.20.0/t48.-1", "0.20.1/t0.-1", "0.20.1/t48.-1", "0.20.102/t0.-1", "0.20.3/t48.-1", "0.3.0/t0.-1", "0.3.1/t0.-1", "0.3.1/t1.-1",
        "0.3.1/t2.0", "0.3.1/t2.2", "0.3.18/t0.-1", "0.3.192/t0.-1", "0.3.192/t2.1", "0.3.192/t2.4", "0.3.198/t0.-1", "0.3.5/t0.-1", "0.3.5/t1.-1", "0.3.5/t2.0", "0.3.5/t2.1",
        "0.3.5/t2.2", "0.3.5/t5.-1", "0.5.193/t8.-1", "0.6.1/t0.-1", "0.6.13/t0.-1", "0.6.13/t5.-1", "0.6.3/t0.-1", "0.6.4/t0.-1", "0.6.5/t0.-1", "0.7.11/t0.-1", "0.7.193/t0.-1",
        "0.7.199/t11.-1", "0.7.199/t8.-1", "0.7.6/t0.-1", "0.7.6/t1.-1", "0.7.6/t2.0", "0.7.6/t2.1", "0.7.6/t2.2", "0.7.6/t5.-1", "0.7.7/t0.-1", "0.7.7/t2.0", "0.7.7/t2.1",
        "0.7.8/t0.-1", "1.0.6/t8.-1"};
        const std::string key = std::to_string(info.discipline) + "." + std::to_string(info.category) + "." + std::to_string(info.number) + "/t" + std::to_string(info.productTemplate) + "." + std::to_string(info.derived);
        return kelvin.count(key) ? 1 : asIs.count(key) ? 0 : -1;
    }
}
