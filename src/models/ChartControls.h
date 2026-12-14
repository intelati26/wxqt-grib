// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#ifndef CHARTCONTROLS_H
#define CHARTCONTROLS_H

#include <map>
#include <string>
#include <vector>

// The charts of a model that differ only by a number (the hours of an amount, the amount of a chance, the percentile, the level of a wind chart) as one product with a choice for each number
// (product-controls-sketch.txt). The numbers are the `#` of the chart alias table's group ("ppp_#h_qpf_p#": the hours and the percentile); each is a dimension with its own values, chosen
// independently of the others. A combination that has no chart is not made up: it says so (`idAt` is empty), and the picker greys it. Only the groups whose numbers can be named with
// confidence (hours, an amount, a percentile, a level) are folded; the rest stay in the list as they are.
namespace ChartControls {

struct Dimension {
    std::string name;                   // "Hours", "Amount", "Percentile", "Level"
    std::vector<std::string> values;    // as shown ("24 h", "0.50 in", "90th", "500 mb"), in order
    std::vector<std::string> raw;       // the same in the ids' own text ("24", "0.5", "90", "500")
};

struct Folded {
    std::string pattern;                // the alias group
    std::string title;                  // what the charts are, without the numbers
    std::vector<Dimension> dimensions;
    std::vector<std::string> ids;       // the charts of the model that make it, in the order given
    // the chart of a choice of one value for each dimension ("" when the model has none); `at` is an index into each dimension's values
    std::string idAt(const std::vector<int>& at) const;
    // the choice of a chart id: empty when it is not one of this group's
    std::vector<int> atOf(const std::string& id) const;
    // `at` with dimension `changed` set to `value` and the others moved the least that reaches a chart (the first such); empty when no chart has that value at all
    std::vector<int> nearest(const std::vector<int>& at, size_t changed, int value) const;
    // whether some chart has value `value` of dimension `d` when the other dimensions are as in `at`
    bool allowed(const std::vector<int>& at, size_t d, int value) const;
private:
    friend std::vector<Folded> fold(const std::vector<std::string>&, const std::vector<std::string>&);
    std::map<std::vector<int>, std::string> table;
};

// The groups among the charts a model has (their ids, and their labels for the title), each with at least three charts and a numbered dimension that can be named.
std::vector<Folded> fold(const std::vector<std::string>& ids, const std::vector<std::string>& labels);

// the name and unit of the dimensions of an alias group, in order of the `#`s of the pattern, from the pattern and the chart family; an empty name where a number cannot be named
// (exposed for the test)
struct Naming {
    std::vector<std::string> names;     // one per dimension, "" if not nameable; a dimension merged into the previous one (the two numbers of an amount "0p05") has name "+"
};
Naming nameDimensions(const std::string& pattern, const std::string& family);

}  // namespace ChartControls

#endif  // CHARTCONTROLS_H
