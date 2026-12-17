// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#ifndef GFSMODELS_H
#define GFSMODELS_H

#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>
#include "gfs/GfsData.h"

// The models drawn from GRIB, each described once. To add a model:
//   - a *.model file (GfsModelFile.h, docs/model-files.md) in the user's models folder, or a definition in GfsBuiltInModels.cpp for one that ships with the program: no other code
//   - a model whose files this format cannot describe: its Source in GfsData.cpp and its entry in the table in GfsModels.cpp
//   - its own charts, if it has any the GFS does not, in GfsChart.cpp (one function, listed in the map `own` there)
//   - run tests/gfs/run_models.sh (a model that is described incompletely fails) and tests/gfs/run_modelfile.sh (the files make the models they replaced)
// The chart code, the renderer, the model screen and the tests all read this table and name no model themselves. (The models screen still lists the model guidance site's chart names for
// the GFS and the blend until that site goes: `recipeList` is false for them.)
namespace GfsModels {
    // forecast hours in steps: from, to (inclusive), every `step`
    struct Hours {
        int from, to, step;
    };
    // how a model's charts are made from the GFS ones: the same chart pointed at this model's fields
    struct Clone {
        bool enabled{false};
        std::vector<std::string> ids;                  // only these GFS charts (empty: every chart whose fields the model has)
        std::set<std::string> variables;               // the fields the model has (empty: not checked)
        std::set<std::string> levels;                  // the pressure levels it has (empty: not checked)
        std::set<std::string> fields;                  // the pressure level fields it has, "TMP|850 mb" (empty: not checked): for a model that lacks some variable at some levels
        std::vector<std::string> skip;                 // a chart whose id holds any of these is not made
        bool specificHumidity{false};                  // relative humidity has to be worked out from specific humidity
        bool pieces{true};                             // precipitation comes as 6 hour amounts, not running totals
        std::map<std::string, std::string> rename;     // the GFS field name -> the model's own
        std::string labelPrefix;                       // "Mean " for an ensemble mean
        std::vector<std::string> plain;                // charts whose id starts with one of these are made from the GFS chart without the lines MAG draws on it (an ensemble's precipitation has its spread instead)
    };
    enum class Sectors { World, Conus, Storm };       // the regions of the sector list: everywhere, the contiguous United States only, or the storm's own grid
    enum class Missing { Nothing, MainRun, PreviousCycle, PreviousRun };   // when a run lacks a field: nothing, the newest 00 / 06 / 12 / 18Z run, the cycle before six hours further on, or (a run still being posted) one of the last few runs before it
    struct Def {
        std::string id;                                // the model screen's name: "GFS", "RRFS"
        std::string overriddenBy;                      // the file of the person's folder (`override = GFS`) that changes this built-in model, "" when none (docs/model-files.md, "Changing a built-in model")
        std::string label;                             // the credit under a chart
        std::string runNote, legacyRunNote;            // what a run list says beside a run's hour ("0.1 degree"), and for the runs before legacyBefore or read from the legacy files for now ("0.25 degree")
        std::string legacyLabel, legacyBefore;         // the credit under a chart of a run before legacyBefore (yyyyMMddHH), when the model's files changed (the IFS: 0.25 degree before its 0.1 degree set)
        std::string group;                             // where the model screen's picker puts it ("": by its id, or Other)
        std::string alternate;                         // `alternate = ID | what it is`: another model to use meanwhile (the same system from another server, or a comparable model); a chart says so when this one has no run (nothing is mapped or swapped)
        std::string variantOf, variantLabel;           // `variant_of = GFS`: this model is the same model at another resolution, one entry of the model list (a dropdown under it); `variant_label = 0.5 degree` is how the dropdown says it (the base model has a label too)
        std::string alternateNote;                     // the words after the "|": what the alternate is
        std::string why;                               // why the model matters, in a few sentences (the Help screen)
        struct Link {
            std::string kind;                          // wikipedia (an article about the model), background (about the idea), docs (the people who run it), source (where the data is read from)
            std::string label;
            std::string url;
        };
        std::vector<Link> links;
        std::function<GfsData::Source(const std::string& storm)> source;   // storm only means anything to a model that follows one
        Sectors sectors{Sectors::World};
        std::vector<Hours> hours;                      // the forecast hours the model screen offers
        bool hourlyRuns{false};                        // a run every hour in the run list, not four a day
        bool quarterAnalysis{false};                   // an analysis every 15 minutes (RTMA-RU): a time of the 15 minute viewer is the analysis of that moment, not a forecast of the run
        bool subhourly{false};                         // its 15 minute surface files are read (the RRFS and HRRR): the model screen has a button for the 15 minute viewer
        int cycleStep{6};                              // hours between runs when not hourly (GEPS: 12, so the run list is 00Z and 12Z)
        bool noCheck{false};                           // `source_check = off | why`: the daily checks (the state of the source, the catalogue) leave it out: archive only, or a source that is not a server (a run on this computer)
        std::string noCheckWhy;                        // the words after the "|"
        bool storm{false};                             // the model is run for a storm: its screen picks the storm, and its grid is the storm's
        bool overlays{false};                          // the GFS set of lines and wind barbs can be ticked onto its charts (a model may have overlays of its own besides)
        bool recipeList{false};                        // the model screen lists the charts in the registry (false: the older list kept from the model guidance site)
        Missing onMissing{Missing::Nothing};
        int preloadHours{24};                          // how many hours ahead of the one shown the model screen draws on its own (a run that is shorter than a day is drawn whole)
        std::function<int(int cycleHour)> runLength;   // the last forecast hour of the run made at that hour of the day, when it varies (the hourly runs of the RRFS reach 18 hours, the main ones 84)
        Clone clone;
        // An ensemble's members, for the charts that are made of them (docs/model-files.md, "Ensembles"): what every ensemble's charts, the member picker and the pooled ensemble read
        struct Ensemble {
            std::vector<std::string> names;            // `members = c00, p01-p30`: the member as the files name it (a want's stat), in order
            std::vector<std::string> keys;             // `member_keys = 1-5`: what a chart keeps each one's grid under after its prefix, when not the name (REFS: r1 for m001); empty: the names
            std::string label{"Member {n}"};           // `member_label`: {n} the member's number, {nn} with two digits; c00 is always "Control"
            std::string choices;                       // `member_choices`: "mean" (a chart of the mean's fields offers the mean, then each member), "member_charts" (the member_ charts offer each member), "": none
            std::vector<std::pair<std::string, std::string>> pool;   // `pool = IFS-ENS I, GEFS G, GEPS C`: the ensembles pooled into this one, and the letter before each one's member numbers
            std::vector<std::string> chances;          // `chance_fields = wind_over, rain_over, ...`: the chance charts of a field over or under a value that "Build a chart" offers (GfsChance.cpp)
            std::string forecast{"{hour} hour fcst"};  // `member_forecast`: how the members' files name a field of one time ("any": a file of its own, whatever it says)
            std::string precip;                        // `member_precip`: "pieces 6" (the amount of the 6 hours to each file) or "total <forecast>" (the total since the start: "total 0-{hour} hour acc fcst")
        };
        Ensemble ensemble;
    };
    // where a model goes in the model picker's tree and in the Help screen (global, regional, convection allowing, ensembles ...): the file's `group`, else by its id
    std::string pickerGroup(const std::string& id);
    // the folder of the user's own *.model files (set before the first call of all(): the registry is made once), and the files in it that were not used and why
    void setUserFolder(const std::string& folder);
    std::string userFolderPath();   // the folder set (empty before)
    std::vector<std::string> userProblems();
    // in the order they are listed and their charts made
    const std::vector<Def>& all();
    const Def * find(const std::string& id);
    // the note for a run in a list of runs ("0.25 degree"), or "" when the model has none
    std::string runNote(const std::string& id, const std::string& runId);
    // true for a model drawn from GRIB (including the storm model)
    bool draws(const std::string& id);
    // a model that looks ahead: not an analysis (RTMA, URMA and the other models with one hour, the analysis) and not a product of another's forecasts (the WPC probabilistic precipitation portal)
    bool isForecast(const std::string& id);
    // a hurricane model, run for one storm at a time: its areas are the storms
    bool isStormModel(const std::string& id);
    // the models whose charts can have lines and barbs ticked onto them
    std::vector<std::string> overlayModels();
}

#endif  // GFSMODELS_H
