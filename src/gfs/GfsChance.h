// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#ifndef GFSCHANCE_H
#define GFSCHANCE_H

#include <string>
#include <vector>
#include "gfs/GfsChart.h"

// The chance of a field over or under a value, for every ensemble whose definition offers it (`chance_fields`): one set of templates and one way of making the charts (GfsChance.cpp)
namespace GfsChart {
namespace detail {
    std::vector<Template> chanceTemplates(const std::string& model);   // the templates of the model's `chance_fields`, in their order
    void addChanceGenerators();                                        // the charts made on request: "<model>|<field>" (and the GEFS's plain ids, as before)
    std::vector<std::string> chanceFieldIds();                         // every field there is (the model file reader checks `chance_fields` against it)
}
}

#endif  // GFSCHANCE_H
