// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#include "gfs/GfsRainClimate.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <vector>
#include <QByteArray>
#include <QFile>

struct GfsRainClimate::Table {
    bool ok{false};
    int columns{0}, rows{0};
    double lon0{0.0}, lat0{0.0}, step{0.25};
    std::vector<uint16_t> values;   // month, percentile, row, column
};

const GfsRainClimate& GfsRainClimate::shared() {
    static const GfsRainClimate instance;
    return instance;
}

GfsRainClimate::GfsRainClimate() {
    static Table loaded;
    table = &loaded;
    QFile file{":/res/rainpct.bin"};
    if (!file.open(QIODevice::ReadOnly)) {
        return;
    }
    const QByteArray bytes = file.readAll();
    constexpr int header = 4 + 8 + 24;
    if (bytes.size() < header || std::memcmp(bytes.constData(), "RNP1", 4) != 0) {
        return;
    }
    int32_t size[2];
    double geometry[3];
    std::memcpy(size, bytes.constData() + 4, 8);
    std::memcpy(geometry, bytes.constData() + 12, 24);
    const size_t cells = static_cast<size_t>(size[0]) * static_cast<size_t>(size[1]) * 12 * 3;
    if (size[0] <= 0 || size[1] <= 0 || static_cast<size_t>(bytes.size()) != header + cells * 2) {
        return;
    }
    loaded.columns = size[0];
    loaded.rows = size[1];
    loaded.lon0 = geometry[0];
    loaded.lat0 = geometry[1];
    loaded.step = geometry[2];
    loaded.values.resize(cells);
    std::memcpy(loaded.values.data(), bytes.constData() + header, cells * 2);
    loaded.ok = true;
}

bool GfsRainClimate::loaded() const {
    return table->ok;
}

double GfsRainClimate::mm(int month, Percentile percentile, double lon, double lat) const {
    const double none = std::numeric_limits<double>::quiet_NaN();
    if (!table->ok || month < 1 || month > 12) {
        return none;
    }
    const double fx = (lon - table->lon0) / table->step - 0.5, fy = (table->lat0 - lat) / table->step - 0.5;   // (between the centers of the cells)
    const int column = static_cast<int>(std::floor(fx)), row = static_cast<int>(std::floor(fy));
    const double wx = fx - column, wy = fy - row;
    if (column < -1 || row < -1 || column >= table->columns || row >= table->rows) {
        return none;
    }
    const size_t plane = static_cast<size_t>(table->columns) * static_cast<size_t>(table->rows);
    // the four cells round the place, each by its nearness, the ones with no value (too dry, or off the country) left out: a smooth change from cell to cell, not squares
    double sum = 0.0, weights = 0.0;
    for (int dr = 0; dr <= 1; dr++) {
        for (int dc = 0; dc <= 1; dc++) {
            const int r = row + dr, c = column + dc;
            if (r < 0 || c < 0 || r >= table->rows || c >= table->columns) {
                continue;
            }
            const auto v = table->values[(static_cast<size_t>(month - 1) * 3 + static_cast<size_t>(percentile)) * plane + static_cast<size_t>(r) * static_cast<size_t>(table->columns) + static_cast<size_t>(c)];
            if (v == 65535) {
                continue;
            }
            const double w = (dc == 0 ? 1.0 - wx : wx) * (dr == 0 ? 1.0 - wy : wy);
            sum += w * v / 10.0;
            weights += w;
        }
    }
    if (weights > 0.25) {
        return sum / weights;
    }
    return none;
}
