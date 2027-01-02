// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#ifndef MODELSECTIONVIEWER_H
#define MODELSECTIONVIEWER_H

#include <memory>
#include <string>
#include <utility>
#include <vector>
#include <QComboBox>
#include <QLabel>
#include "gfs/GfsRender.h"
#include "ui/Window.h"

class ModelSectionChart;

// A model sliced along a line drawn on the map (ModelSection): distance across, pressure up (by its logarithm), colored by the field chosen, with lines of potential temperature, the
// freezing line and the winds.
class ModelSectionViewer : public Window {
public:
    ModelSectionViewer(Window * parent, const std::string& model, const std::string& run, const std::vector<int>& hours, int hour, std::pair<double, double> from, std::pair<double, double> to);

private:
    void load();
    void closeEventCustom() override { closed = true; }
    std::string model;
    std::string run;
    std::pair<double, double> from;
    std::pair<double, double> to;
    QComboBox * fieldBox{};
    QComboBox * hourBox{};
    QLabel * status{};
    ModelSectionChart * chart{};
    std::shared_ptr<GfsRender::Session> session{std::make_shared<GfsRender::Session>()};
    bool closed{false};
    bool loading{false};
};

#endif  // MODELSECTIONVIEWER_H
