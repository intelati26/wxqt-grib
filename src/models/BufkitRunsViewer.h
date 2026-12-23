// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#ifndef BUFKITRUNSVIEWER_H
#define BUFKITRUNSVIEWER_H

#include <string>
#include <vector>
#include <QDateTime>
#include "misc/NbmText.h"
#include "sounding/UtilityBufkit.h"
#include "ui/ComboBox.h"
#include "ui/ControlRow.h"
#include "ui/Text.h"
#include "ui/VBox.h"
#include "ui/Window.h"

using std::string;

class RunsCanvas;

// How a model's forecast for one valid time at one station changes from run to run (the reverse of a plume: one place and one valid time, one dot for each run): the surface dewpoint, temperature,
// wind, sea level pressure, precipitation or cloud of the BUFKIT file of every run the feed carries (and the ones kept from earlier reads), oldest first, the newest run marked. Opened from a BUFKIT sounding.
class BufkitRunsViewer : public Window {
public:
    BufkitRunsViewer(Window * parent, const string& model, const string& station, const QDateTime& validUtc);

    void showNumber(int field);   // the n-th field of the list (a test route)
    void useBlend();   // the NBM bulletins as the source (a test route and the saved choice)

private:
    void start();
    void showField();
    void startBlend();
    void closeEventCustom() override;

    string model, station;
    QDateTime valid;
    VBox box;
    ControlRow rowTop;
    Text textInfo;
    ComboBox comboField;
    ComboBox comboSource;   // the model's own BUFKIT runs, or the NBM bulletins of every run back to 11 days
    RunsCanvas * canvas;
    std::vector<UtilityBufkit::Run> runs;
    std::vector<NbmText::RunValue> blendRuns;   // (the NBM source: the field's code is picked in showField)
    std::string blendCode;
    int generation{0};
    bool closed{false};
};

#endif  // BUFKITRUNSVIEWER_H
