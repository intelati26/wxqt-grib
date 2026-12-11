// *****************************************************************************
// * Copyright (c) 2020, 2021, 2022, 2023, 2024 joshua.tee@gmail.com. All rights reserved.
// *
// * Refer to the COPYING file of the official project for license.
// *****************************************************************************

#include "util/UtilityUI.h"
#include <QPainter>
#include <algorithm>
#include <cmath>
#include <QDebug>
#include <QGuiApplication>
#include <QScreen>  // KEEP
#include <QInputDevice>

vector<int> UtilityUI::getScreenBounds() {
    const auto screen = QGuiApplication::primaryScreen();
    // int height = screen->availableSize().height();
    // int width = screen->availableSize().width();
    const auto height = screen->availableGeometry().height();
    const auto width = screen->availableGeometry().width();
    // qDebug() << height << " " << width << " " << screen->orientation();
    // 970   1920   Qt::PrimaryOrientation (Mac)
    // 720   360   Qt::PortraitOrientation (PinePhone Pro)
    // 360   720   Qt::LandscapeOrientation (PinePhone Pro)
    if (screen->orientation() == Qt::PortraitOrientation || screen->orientation() == Qt::LandscapeOrientation) {
        // return {height, width};
    }
    return {width, height};
}

bool UtilityUI::isMobile() {
    // at5 only
    // QList<const QTouchDevice *> QTouchDevice::devices()
    // auto touchDevices = QTouchDevice::devices()

    // qDebug() << QInputEvent::device();
    // QInputDevice::DeviceType::Mouse TouchScreen
    // QList<const QInputDevice *> QInputDevice::devices()

    for (const auto device : QInputDevice::devices()) {
        qDebug() << device->type();
    }

    const auto screen = QGuiApplication::primaryScreen();
    // qDebug() << height << " " << width << " " << screen->orientation();
//    qDebug() << screen->orientation();
    // 970   1920   Qt::PrimaryOrientation (Mac)
    // 720   360   Qt::PortraitOrientation (PinePhone Pro)
    // 360   720   Qt::LandscapeOrientation (PinePhone Pro)
    if (screen->orientation() == Qt::PortraitOrientation || screen->orientation() == Qt::LandscapeOrientation) {
        return true;
    }
    return false;
}

int UtilityUI::getImageWidth(int numberOfImages) {
    const auto dim = getScreenBounds();
    return static_cast<int>(dim[0] / numberOfImages) - 15;
}

int UtilityUI::getImageWidth2(int numberOfImages, double width) {
    return static_cast<int>(width / numberOfImages) - 15;
}

void UtilityUI::updateImage(QLabel * label, const QByteArray& data, int imageSize, bool white) {
    auto source = QImage::fromData(data);
    if (white && source.hasAlphaChannel()) {
        QImage flat{source.size(), QImage::Format_RGB32};
        flat.fill(Qt::white);
        QPainter painter{&flat};
        painter.drawImage(0, 0, source);
        painter.end();
        source = flat;
    }
    // the picture at the screen's own pixels: a card 350 wide on a screen at 150% is 525 pixels across, and a picture made 350 wide would be stretched to fill them (soft text and lines)
    const double ratio = std::max(1.0, label->devicePixelRatioF());
    const auto pixmap = QPixmap::fromImage(source);
    const double width = pixmap.width();
    const double height = pixmap.height();
    const int pixels = static_cast<int>(std::lround(imageSize * ratio));
    auto pixmapResized = pixmap.scaled(pixels, static_cast<int>(std::lround(pixels * (height / width))), Qt::KeepAspectRatio, Qt::SmoothTransformation);
    pixmapResized.setDevicePixelRatio(ratio);
    label->setPixmap(pixmapResized);
}

void UtilityUI::removeChildren(QLayout * layout) {
    const auto deleteWidgets = true;
    while (QLayoutItem * item = layout->takeAt(0)) {
        if (deleteWidgets) {
            if (QWidget * widget = item->widget())
                widget->deleteLater();
        }
        if (QLayout * childLayout = item->layout())
            removeChildren(childLayout);
        delete item;
    }
}
