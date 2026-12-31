// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#ifndef MODELSCREEN_H
#define MODELSCREEN_H

#include <map>
#include <string>
#include <QComboBox>
#include <QDateTime>
#include <QStackedWidget>
#include "gfs/ChartSelection.h"
#include "models/PageLink.h"
#include "ui/VBox.h"
#include "ui/Window.h"

using std::string;

// The one model screen: every source of model charts in one window, chosen in the box at the top. The charts drawn here from the models' data (the Model Viewer),
// SPC's REFS store with all its products, SPC's post-processed probabilities, NSSL's CAMs pictures and the picture models that are kept until they are retired
// (SPC HRRR, NSSL WRF, WPC GEFS, SPC HREF). Each source is its own screen as before, made the first time it is chosen and kept while the window is open.
class ModelScreen : public Window {
public:
    // source: one of the ids of sources() ("" the one used last)
    // given: the time and area it opens on, as far as the source has them (none: the source's own)
    explicit ModelScreen(Window * parent, const string& source = {}, const PageLink& given = {});
    // another source: at the time and area looked at on the page that is left (carry false: what it shows is given to it next)
    void showSource(const string& id, bool carry = true);
    // the Model Viewer on a model, at the run and hour whose valid time is `validUtc` (the history page)
    void openAt(const string& model, const QDateTime& validUtc);
    void applySelection(const ChartSelection& chosen);   // opens the NCEP page on that chart
    void openPanes(const std::vector<std::pair<string, string>>& panes, const string& sector, const QDateTime& valid);   // up to four charts (model, chart) side by side (ModelViewer::openPanes)
    void showMap(const ChartSelection& chosen);          // the map (the model chart on it, the same selection) in the place of the pictures; applySelection brings the pictures back
    void applyVariants(const ChartSelection& chosen);   // the Model Viewer page takes the lines, members and variants of a chart handed over (ModelViewer::applyVariants)
    struct Source {
        const char * id;
        const char * label;
    };
    static const std::vector<Source>& sources();

private:
    Window * make(const string& id);
    void syncViewBox();
    void closeEventCustom() override;
    VBox box;
    QComboBox * combo{};
    QComboBox * viewBox{};   // Picture | Map, for the page of the charts drawn here
    QStackedWidget * stack{};
    std::map<string, Window *> pages;
    string shown;
    PageLink link;           // the time and area last chosen on any page
    void leavePage();        // takes them from the page on show
    void linkPage();         // gives them to the page on show
};

#endif  // MODELSCREEN_H
