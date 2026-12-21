// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#ifndef BUFKITRUNSVIEWER_H
#define BUFKITRUNSVIEWER_H

#include <string>
#include <vector>
#include <QDateTime>
#include "sounding/UtilityBufkit.h"
#include "ui/ComboBox.h"
#include "ui/ControlRow.h"
#include "ui/Text.h"
#include "ui/VBox.h"
#include "ui/Window.h"

using std::string;

class RunsCanvas;

// How a model's forecast for one valid time at one station changes from run to run (the reverse of a plume: one place and one valid time, one dot for each run): the surface dewpoint, temperature
// or wind of the BUFKIT file of every run the feed carries (and the ones kept from earlier reads), oldest first, the newest run marked. Opened from a BUFKIT sounding.
class BufkitRunsViewer : public Window {
public:
    BufkitRunsViewer(Window * parent, const string& model, const string& station, const QDateTime& validUtc);

private:
    void start();
    void showField();
    void closeEventCustom() override;

    string model, station;
    QDateTime valid;
    VBox box;
    ControlRow rowTop;
    Text textInfo;
    ComboBox comboField;
    RunsCanvas * canvas;
    std::vector<UtilityBufkit::Run> runs;
    int generation{0};
    bool closed{false};
};

#endif  // BUFKITRUNSVIEWER_H
