// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#ifndef COMPARETILE_H
#define COMPARETILE_H

#include <memory>
#include <QFrame>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>
#include "models/ChartHover.h"
#include "ui/ZoomImage.h"

// One extra tile of the model screen's comparison: a caption saying what it shows, a button to change that, and the chart (zoomable, with the hover read-out). The model screen
// draws into it and keeps its zoom and place equal to the other tiles'.
class CompareTile : public QFrame {
public:
    explicit CompareTile(QWidget * parent) : QFrame{parent}, caption{new QLabel{this}}, change{new QPushButton{"Change...", this}}, barbs{new QPushButton{"Barbs", this}}, image{new ZoomImage{nullptr}} {
        setFrameShape(QFrame::StyledPanel);
        auto * column = new QVBoxLayout{this};
        column->setContentsMargins(2, 2, 2, 2);
        column->setSpacing(2);
        auto * head = new QHBoxLayout;
        caption->setStyleSheet("font-weight: bold;");
        caption->setWordWrap(true);   // a long caption wraps in a narrow tile instead of running out of it
        head->addWidget(caption, 1);
        barbs->setToolTip("The wind barbs of this pane: the same as the main chart's (as they were), none, or a set of its own.");
        head->addWidget(barbs);
        head->addWidget(change);
        column->addLayout(head);
        image->setParent(this);
        image->setCrosshairMode(true);
        column->addWidget(image, 1);
        hover = std::make_unique<ChartHover>(image);
        message = new QLabel{image};
        message->setWordWrap(true);
        message->setAlignment(Qt::AlignCenter);
        message->setStyleSheet("QLabel { color: #d0d0d0; background: #303030; padding: 12px; }");   // (solid: the picture that was may be another model's)
        message->hide();
    }
    // a drawn chart: a new picture of the same chart keeps the zoom
    void setChart(const PackedPicture& picture, std::shared_ptr<GfsChart::Probe> newProbe, const std::string& chartKey) {
        probe = newProbe;
        message->hide();
        image->setPicture(picture, chartKey == shownChart && image->hasImage());
        shownChart = chartKey;
        shownPicture = picture;
        hover->set(newProbe);
    }
    void setChart(const QByteArray& png, std::shared_ptr<GfsChart::Probe> newProbe, const std::string& chartKey) {   // (a picture that came as a PNG)
        setChart(PackedPicture::fromPng(png), std::move(newProbe), chartKey);
    }
    // nothing to show (the chart is not in that model, or the run has no such hour): the reason, over the picture that was
    void setMessage(const QString& text) {
        message->setText(text);
        message->setGeometry(image->rect());
        message->show();
        message->raise();
        hover->set(nullptr);
    }
    void resizeEvent(QResizeEvent * event) override {
        QFrame::resizeEvent(event);
        message->setGeometry(image->rect());
    }
    QLabel * caption;
    QPushButton * change;
    QPushButton * barbs;
    ZoomImage * image;
    std::unique_ptr<ChartHover> hover;
    std::shared_ptr<GfsChart::Probe> probe;
    PackedPicture shownPicture;   // (its PNG made when a save or another window asks)
    std::string shownChart;

private:
    QLabel * message;
};

#endif  // COMPARETILE_H
