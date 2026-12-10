// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#ifndef GFSMEMBERS_H
#define GFSMEMBERS_H

#include <functional>
#include <string>
#include <vector>
#include "gfs/GfsChart.h"

// What every ensemble's charts work out from their members, in one place: the share of the members that pass a test, the mean and the spread, and percentiles. The members' grids are looked
// up once (not at every point), and the points are shared out over the cores. A member missing from the grids is left out, as a member with no value there is.
namespace GfsMembers {
    // ---- an ensemble's members, from its definition (`members`, `member_keys`, `member_label`, `pool`: docs/model-files.md, "Ensembles")
    struct Member {
        std::string name;      // as the files name it (a want's stat): "p01", "e17", "m003"
        std::string key;       // after a chart's prefix, the key of its grid: the name, or `member_keys` ("3")
        std::string label;     // "Member 1", "Control", "REFS M03"
        int number{0};         // the digits of the name
    };
    std::vector<Member> of(const std::string& model);
    std::vector<std::string> names(const std::string& model);
    std::vector<std::string> keys(const std::string& model);
    // the same field of every member, its grid kept under prefix + the member's key
    std::vector<GfsData::Need> needs(const std::string& model, const std::string& prefix, const std::string& variable, const std::string& level, int hour, const std::string& forecast);
    std::vector<GfsData::Want> wants(const std::string& model, const std::string& prefix, const std::string& variable, const std::string& level, const std::string& forecast);
    // the members of the ensembles a pooled one (`pool`) is made of: each one's source, its name there, and its tag (the pool's letter and the member's number, "G07")
    std::vector<GfsChart::PoolMember> pool(const std::string& model);

    // the members' grids under the keys prefix + name, for each prefix: layers[member][prefix] (nullptr: not there, or not the size of the first grid found)
    struct Layers {
        std::vector<std::vector<const float *>> of;
        GfsGrid::Grid shape;   // the first grid found: the result's grid (empty when no member was found)
        size_t cells() const { return shape.values.size(); }
    };
    Layers layers(const GfsChart::Grids& grids, const std::vector<std::string>& prefixes, const std::vector<std::string>& names);
    // the grids of the members of one prefix (nullptr where there is none)
    std::vector<const float *> one(const GfsChart::Grids& grids, const std::string& prefix, const std::vector<std::string>& names, GfsGrid::Grid * shape = nullptr);

    // The percentage of the members that pass `test` at each point: test(layers of the member, point) is 1 (passes), 0 (does not) or -1 (no data there; not counted). A member with a missing layer
    // is not counted. NaN where no member counts.
    GfsGrid::Grid share(const Layers& layers, const std::function<int(const std::vector<const float *>& member, size_t at)>& test);

    // the mean and the spread (standard deviation, of the population) of the members, times `scale`: a value counts when it is finite (`finiteOnly`) or not NaN; the mean needs one, the spread
    // `spreadNeeds` (NaN else; the REFS charts say 0 where one member has a value, the others nothing). Either output may be nullptr.
    void meanSpread(const std::vector<const float *>& members, const GfsGrid::Grid& shape, double scale, bool finiteOnly, GfsGrid::Grid * mean, GfsGrid::Grid * spread, int spreadNeeds = 2);

    // the values at each point that are not NaN, sorted, handed to `use(values, at)`: the rest of a percentile (or any order statistic) chart
    void sorted(const std::vector<const float *>& members, size_t cells, const std::function<void(const std::vector<float>& values, size_t at)>& use);
    // the `percent` percentile of sorted values (linear between the two nearest ranks)
    float percentile(const std::vector<float>& values, double percent);

    // drops the members' grids (31 or 50 of them are a lot to carry once the chart's own grid is made)
    void drop(GfsChart::Grids& grids, const std::vector<std::string>& prefixes, const std::vector<std::string>& names);
}

#endif  // GFSMEMBERS_H
