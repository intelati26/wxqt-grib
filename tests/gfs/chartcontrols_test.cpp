// Tests of the chart picker's controls (ChartControls): for every model, the charts that differ only by a number fold into products, each chart of a fold has its own choice and the
// choice gives the chart back, no combination offered is made up, a combination with no chart is empty, "nearest" reaches a real chart, and the numbers are named.
#include <cstdlib>
#include <QSettings>
#include "util/MyApplication.h"
#include <cstdio>
#include <map>
#include <set>
#include <string>
#include "gfs/ChartAlias.h"
#include "gfs/GfsChart.h"
#include "models/ChartControls.h"

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); failures++; } } while (0)

int main() {
    MyApplication::preferences = new QSettings{"/tmp/wxqt_test_prefs.ini", QSettings::IniFormat};
    // the naming of the numbers of the groups that matter
    using ChartControls::nameDimensions;
    CHECK((nameDimensions("ppp_#h_qpf_p#", "Amount (expected, percentile)").names == std::vector<std::string>{"Hours", "Percentile"}));
    CHECK((nameDimensions("ppp_#h_qpf_prob_#p#", "Chance").names == std::vector<std::string>{"Hours", "Amount", "+"}));
    CHECK((nameDimensions("prob_#h_snow_#in", "Chance").names == std::vector<std::string>{"Hours", "Amount"}));
    CHECK((nameDimensions("precip_p#", "Precipitation (period)").names == std::vector<std::string>{"Hours"}));
    CHECK((nameDimensions("#_wnd_ht", "Value (field at a level)").names == std::vector<std::string>{"Level"}));
    CHECK(nameDimensions("rh#m_s#m_prob_t<#_t>#", "Chance").names.front().empty());   // not named: stays in the list

    std::map<std::string, std::vector<std::string>> byModel, labelsByModel;
    for (const auto& product : GfsChart::products()) {
        byModel[product.source].push_back(product.id);
        labelsByModel[product.source].push_back(product.label);
    }
    int models = 0, foldsTotal = 0, folded = 0, charts = 0;
    for (const auto& [model, ids] : byModel) {
        const auto folds = ChartControls::fold(ids, labelsByModel[model]);
        models++;
        charts += static_cast<int>(ids.size());
        std::set<std::string> seen;
        for (const auto& f : folds) {
            foldsTotal++;
            if (const char * only = std::getenv("FOLDS"); only && (std::string{only} == "*" || std::string{only} == model)) {   // FOLDS=<model>|*: what the picker folds, for looking
                std::printf("%s | %s (%zu)", model.c_str(), f.title.c_str(), f.ids.size());
                for (const auto& d : f.dimensions) {
                    std::printf(" | %s:", d.name.c_str());
                    for (const auto& v : d.values) {
                        std::printf(" %s", v.c_str());
                    }
                }
                std::printf(" || ");
                for (const auto& id : f.ids) {
                    std::printf("%s ", id.c_str());
                }
                std::printf("\n");
            }
            CHECK(f.ids.size() >= 2 && !f.dimensions.empty() && !f.title.empty());
            {
                std::set<std::string> names;
                int choices = 0;   // the dropdowns with something to choose
                for (const auto& d : f.dimensions) {
                    CHECK(names.insert(d.name).second);   // no two dropdowns of one name
                    choices += d.values.size() > 1 ? 1 : 0;
                }
                CHECK(f.ids.size() >= 3 || choices == 1);   // two charts are a fold only when one thing tells them apart
            }
            for (const auto& d : f.dimensions) {
                CHECK(!d.name.empty() && d.values.size() == d.raw.size() && !d.values.empty());
            }
            for (const auto& id : f.ids) {
                folded++;
                CHECK(seen.insert(id).second);   // a chart is in one fold
                const auto at = f.atOf(id);
                CHECK(at.size() == f.dimensions.size());
                CHECK(f.idAt(at) == id);          // the choice gives the chart back
                for (size_t d = 0; d < at.size(); d++) {
                    CHECK(f.allowed(at, d, at[d]));
                }
            }
            // every combination: a chart of the model, or empty; none made up
            std::vector<int> at(f.dimensions.size(), 0);
            std::set<std::string> reached;
            while (true) {
                const auto id = f.idAt(at);
                if (!id.empty()) {
                    CHECK(std::find(f.ids.begin(), f.ids.end(), id) != f.ids.end());
                    reached.insert(id);
                }
                size_t d = 0;
                while (d < at.size() && ++at[d] == static_cast<int>(f.dimensions[d].values.size())) {
                    at[d++] = 0;
                }
                if (d == at.size()) {
                    break;
                }
            }
            CHECK(reached.size() == f.ids.size());   // every chart is reachable by the dropdowns
            // nearest: from any chart to any value of any dimension that some chart has
            const auto start = f.atOf(f.ids.front());
            for (size_t d = 0; d < f.dimensions.size(); d++) {
                for (int v = 0; v < static_cast<int>(f.dimensions[d].values.size()); v++) {
                    const auto n = f.nearest(start, d, v);
                    if (!n.empty()) {
                        CHECK(n[d] == v && !f.idAt(n).empty());
                    }
                }
            }
        }
    }
    {   // the picker greys a period the hour on view cannot show: a chart with a period has nothing to read before it
        const auto * rain = GfsChart::product("pmm_precip_p06", "REFS");
        CHECK(rain != nullptr);
        if (rain) {
            CHECK(GfsChart::needs(*rain, 3).empty());
            CHECK(!GfsChart::needs(*rain, 12).empty());
        }
    }
    {   // the SPC's chances are offered as lines on the global models' charts (not on the SPC's own)
        int post = 0;
        for (const auto& choice : GfsChart::overlayChoices("GFS")) {
            post += choice.id.compare(0, 5, "post:") == 0 && choice.group == "SPC chances" ? 1 : 0;
        }
        CHECK(post >= 15);
        for (const auto& choice : GfsChart::overlayChoices("SPCPOST")) {
            CHECK(choice.id.compare(0, 5, "post:") != 0);
        }
    }
    std::printf("%d models, %d charts, %d folds holding %d charts\n", models, charts, foldsTotal, folded);
    CHECK(foldsTotal > 20);
    std::printf(failures ? "FAILED %d\n" : "OK\n", failures);
    return failures ? 1 : 0;
}
