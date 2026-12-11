// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#include "objects/PackedPicture.h"
#include <QBuffer>
#include <algorithm>
#include <cstring>
#include <functional>
#include <thread>
#include <vector>

struct PackedPicture::Data {
    QSize size;
    QImage::Format format{QImage::Format_Invalid};
    qsizetype bytesPerLine{0};
    int rowsPerBand{0};
    std::vector<QByteArray> bands;   // zlib (Qt's own, in every build) at its fastest level: each band of rows on its own
    QByteArray png;                  // the picture as it came, when it came as a PNG
};

namespace {
    constexpr int bandCount = 8;
    void eachBand(int bands, const std::function<void(int)>& job) {   // the bands on their own threads (the zlib of one band is about 3 ms)
        std::vector<std::thread> running;
        for (int b = 1; b < bands; b++) {
            running.emplace_back(job, b);
        }
        job(0);
        for (auto& thread : running) {
            thread.join();
        }
    }
}

PackedPicture PackedPicture::pack(const QImage& image) {
    PackedPicture out;
    if (image.isNull()) {
        return out;
    }
    auto data = std::make_shared<Data>();
    data->size = image.size();
    data->format = image.format();
    data->bytesPerLine = image.bytesPerLine();
    data->rowsPerBand = (image.height() + bandCount - 1) / bandCount;
    const int bands = (image.height() + data->rowsPerBand - 1) / data->rowsPerBand;
    data->bands.resize(static_cast<size_t>(bands));
    eachBand(bands, [&] (int b) {
        const int from = b * data->rowsPerBand, to = std::min(image.height(), from + data->rowsPerBand);
        data->bands[static_cast<size_t>(b)] = qCompress(image.constScanLine(from), static_cast<qsizetype>(data->bytesPerLine * (to - from)), 1);
    });
    out.d = std::move(data);
    return out;
}

PackedPicture PackedPicture::fromPng(const QByteArray& png) {
    PackedPicture out;
    if (png.isEmpty()) {
        return out;
    }
    auto data = std::make_shared<Data>();
    data->png = png;
    out.d = std::move(data);
    return out;
}

QSize PackedPicture::size() const {
    if (!d) {
        return {};
    }
    if (d->bands.empty()) {
        return QImage::fromData(d->png).size();
    }
    return d->size;
}

QImage PackedPicture::image() const {
    if (!d) {
        return {};
    }
    if (d->bands.empty()) {
        return QImage::fromData(d->png);
    }
    QImage out{d->size, d->format};
    if (out.isNull() || out.bytesPerLine() != d->bytesPerLine) {
        return {};
    }
    eachBand(static_cast<int>(d->bands.size()), [&] (int b) {
        const auto rows = qUncompress(d->bands[static_cast<size_t>(b)]);
        const int from = b * d->rowsPerBand;
        const qsizetype room = static_cast<qsizetype>(std::min(d->size.height() - from, d->rowsPerBand)) * d->bytesPerLine;
        std::memcpy(out.scanLine(from), rows.constData(), static_cast<size_t>(std::min(room, rows.size())));
    });
    return out;
}

QByteArray PackedPicture::png() const {
    if (!d) {
        return {};
    }
    if (d->bands.empty()) {   // (one that came as a PNG)
        return d->png;
    }
    QByteArray out;   // made each time, not kept: a save is rare, and keeping it would double the frame's memory (a loop's save asks for every frame's)
    QBuffer buffer{&out};
    buffer.open(QIODevice::WriteOnly);
    image().save(&buffer, "PNG", 80);
    return out;
}

size_t PackedPicture::memory() const {
    if (!d) {
        return 0;
    }
    size_t total = static_cast<size_t>(d->png.size());
    for (const auto& band : d->bands) {
        total += static_cast<size_t>(band.size());
    }
    return total;
}
