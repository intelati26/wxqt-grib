// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#ifndef PACKEDPICTURE_H
#define PACKEDPICTURE_H

#include <QByteArray>
#include <QImage>
#include <QSize>
#include <memory>

// A picture kept in memory (a screen's frames: play, the tiles, the ready bar): its pixels packed in bands on several threads (about 8 ms for a chart, 2 ms to unpack, the size of a PNG),
// not a PNG (150 ms to make). The PNG is made only when something asks for one (a save, an export, another window). Copies share the picture.
class PackedPicture {
public:
    PackedPicture() = default;
    static PackedPicture pack(const QImage& image);
    static PackedPicture fromPng(const QByteArray& png);   // a picture that came as a PNG (a file, another screen): kept as it is, decoded when shown
    bool isNull() const { return !d; }
    QSize size() const;
    QImage image() const;
    QByteArray png() const;     // made when asked for (about 40 ms), not kept
    size_t memory() const;      // the bytes it holds (a screen's limit on its frames)

private:
    struct Data;
    std::shared_ptr<Data> d;
};

#endif  // PACKEDPICTURE_H
