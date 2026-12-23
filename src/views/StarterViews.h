// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#ifndef STARTERVIEWS_H
#define STARTERVIEWS_H

#include <string>
#include <utility>
#include <vector>

// Starter views: start from what you want to look at (winter, severe, a quick look ...) instead of from a model or a list of layers. A view is a small record in a text file: the layers of a
// master map and sets of up to four charts that open side by side. It says where a screen starts, never what it can do. The program's own are in the same format as the person's, which are
// read from starter-views.txt in the program's data folder; one with the id of a built-in view takes its place.
//
//   [winter]
//   label = Winter storm
//   note = one line shown with it
//   area = CONUS                      (an area of the Model Viewer, or "place 600": that many kilometers round the current location)
//   map area = place 600             (where the map opens, when it is not the area above)
//   hours = 48                        (the charts open at the valid time this far ahead; 0 or left out: now)
//   layers = radar/mrms, obs/airports (the layers of the master map)
//   charts = Snow by model | WPC-PPP:ppp_48h_median, NBM:snow_ptot     (a line for each set: its name, then model:chart, four at the most; the first is the main one)
namespace StarterViews {

struct ChartSet {
    std::string name;
    std::vector<std::pair<std::string, std::string>> panes;   // model, chart
};

struct View {
    std::string id, label, note;
    std::string area{"CONUS"};
    std::string mapArea;   // "": the same as the area
    int hours{0};
    std::vector<std::string> layers;
    std::vector<ChartSet> charts;
};

// the views of a text; what could not be read is said in `problems`, a line each, and left out
std::vector<View> parse(const std::string& text, std::vector<std::string>& problems);
const char * builtInText();
std::string userFile();   // where the person's own are (it need not exist)
// the built-in views and the person's, charts the program does not have left out (and said in `problems`)
std::vector<View> all(std::vector<std::string>& problems);
// the person's views over the built-in ones: the same id in its place, a new one at the end
std::vector<View> merged(std::vector<View> builtIn, const std::vector<View>& own);
// takes out the panes of models and charts there are not, and the sets with none left
void dropMissing(View& view, std::vector<std::string>& problems);
// the lines of a view, as parse() reads them
std::string format(const View& view);
// the text with this view in it: in the place of the one with its id (whose comments stay), else at the end. The rest of the text is left as it is.
std::string put(const std::string& text, const View& view);
// what was on a screen (its map: layers and mapArea; or its charts: one set, area and hours) made a part of the person's view of that name, a new one or one there is
View withPart(const std::vector<View>& own, const std::string& name, const View& part);
// the kilometers of "place 600", 0 when the area is an area's id
double placeKm(const std::string& area);

}  // namespace StarterViews

#endif  // STARTERVIEWS_H
