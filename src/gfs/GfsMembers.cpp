// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#include "gfs/GfsMembers.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include "gfs/GfsGrid.h"
#include "gfs/GfsModels.h"

namespace {
    // the points shared out over the cores in bands (GfsGrid::forRows over rows of 4096 points)
    void forPoints(size_t cells, const std::function<void(size_t from, size_t to)>& band) {
        constexpr size_t row = 4096;
        const int rows = static_cast<int>((cells + row - 1) / row);
        GfsGrid::forRows(rows, cells, [&] (int from, int to) {
            band(static_cast<size_t>(from) * row, std::min(cells, static_cast<size_t>(to) * row));
        });
    }
}

GfsMembers::Layers GfsMembers::layers(const GfsChart::Grids& grids, const std::vector<std::string>& prefixes, const std::vector<std::string>& names) {
    Layers out;
    for (const auto& name : names) {
        for (const auto& prefix : prefixes) {
            const auto found = grids.find(prefix + name);
            if (found != grids.end() && !found->second.values.empty()) {
                out.shape = found->second;
                break;
            }
        }
        if (!out.shape.values.empty()) {
            break;
        }
    }
    for (const auto& name : names) {
        std::vector<const float *> member;
        for (const auto& prefix : prefixes) {
            const auto found = grids.find(prefix + name);
            member.push_back(found != grids.end() && found->second.values.size() == out.cells() && out.cells() > 0 ? found->second.values.data() : nullptr);
        }
        out.of.push_back(std::move(member));
    }
    return out;
}

std::vector<const float *> GfsMembers::one(const GfsChart::Grids& grids, const std::string& prefix, const std::vector<std::string>& names, GfsGrid::Grid * shape) {
    const auto all = layers(grids, {prefix}, names);
    std::vector<const float *> out;
    for (const auto& member : all.of) {
        out.push_back(member.front());
    }
    if (shape != nullptr) {
        *shape = all.shape;
    }
    return out;
}

GfsGrid::Grid GfsMembers::share(const Layers& layers, const std::function<int(const std::vector<const float *>& member, size_t at)>& test) {
    auto out = layers.shape;
    std::vector<const std::vector<const float *> *> whole;   // the members with every layer
    for (const auto& member : layers.of) {
        if (std::all_of(member.begin(), member.end(), [] (const float * p) { return p != nullptr; })) {
            whole.push_back(&member);
        }
    }
    forPoints(out.values.size(), [&] (size_t from, size_t to) {
        for (size_t i = from; i < to; i++) {
            int n = 0, passed = 0;
            for (const auto * member : whole) {
                const int r = test(*member, i);
                if (r >= 0) {
                    n++;
                    passed += r;
                }
            }
            out.values[i] = n > 0 ? static_cast<float>(100.0 * passed / n) : std::nanf("");
        }
    });
    return out;
}

void GfsMembers::meanSpread(const std::vector<const float *>& members, const GfsGrid::Grid& shape, double scale, bool finiteOnly, GfsGrid::Grid * mean, GfsGrid::Grid * spread, int spreadNeeds) {
    std::vector<const float *> there;
    for (const auto * m : members) {
        if (m != nullptr) {
            there.push_back(m);
        }
    }
    if (mean != nullptr) {
        *mean = shape;
    }
    if (spread != nullptr) {
        *spread = shape;
    }
    forPoints(shape.values.size(), [&] (size_t from, size_t to) {
        for (size_t i = from; i < to; i++) {
            double sum = 0.0, square = 0.0;
            int n = 0;
            for (const auto * m : there) {
                const float v = m[i];
                if (finiteOnly ? std::isfinite(v) : !std::isnan(v)) {
                    sum += v;
                    square += static_cast<double>(v) * v;
                    n++;
                }
            }
            if (mean != nullptr) {
                mean->values[i] = n > 0 ? static_cast<float>(sum / n * scale) : std::nanf("");
            }
            if (spread != nullptr) {
                spread->values[i] = n >= std::max(1, spreadNeeds) ? static_cast<float>(std::sqrt(std::max(0.0, square / n - (sum / n) * (sum / n))) * scale) : std::nanf("");
            }
        }
    });
}

void GfsMembers::sorted(const std::vector<const float *>& members, size_t cells, const std::function<void(const std::vector<float>& values, size_t at)>& use) {
    std::vector<const float *> there;
    for (const auto * m : members) {
        if (m != nullptr) {
            there.push_back(m);
        }
    }
    forPoints(cells, [&] (size_t from, size_t to) {
        std::vector<float> values;
        values.reserve(there.size());
        for (size_t i = from; i < to; i++) {
            values.clear();
            for (const auto * m : there) {
                if (!std::isnan(m[i])) {
                    values.push_back(m[i]);
                }
            }
            std::sort(values.begin(), values.end());
            use(values, i);
        }
    });
}

float GfsMembers::percentile(const std::vector<float>& values, double percent) {
    if (values.empty()) {
        return std::nanf("");
    }
    const double rank = percent / 100.0 * static_cast<double>(values.size() - 1);
    const auto low = static_cast<size_t>(std::floor(rank)), high = static_cast<size_t>(std::ceil(rank));
    return static_cast<float>(values[low] + (values[high] - values[low]) * (rank - static_cast<double>(low)));
}

void GfsMembers::drop(GfsChart::Grids& grids, const std::vector<std::string>& prefixes, const std::vector<std::string>& names) {
    for (const auto& prefix : prefixes) {
        for (const auto& name : names) {
            grids.erase(prefix + name);
        }
    }
}

std::vector<GfsMembers::Member> GfsMembers::of(const std::string& model) {
    std::vector<Member> out;
    const auto * def = GfsModels::find(model);
    if (def == nullptr) {
        return out;
    }
    const auto& e = def->ensemble;
    for (size_t i = 0; i < e.names.size(); i++) {
        Member m;
        m.name = e.names[i];
        m.key = e.keys.size() == e.names.size() ? e.keys[i] : m.name;
        const auto digits = m.name.find_first_of("0123456789");
        m.number = digits == std::string::npos ? static_cast<int>(i) : std::atoi(m.name.c_str() + digits);
        if (m.name == "c00") {
            m.label = "Control";
        } else {
            m.label = e.label;
            const auto two = (m.number < 10 ? "0" : "") + std::to_string(m.number);
            for (const auto& [mark, text] : {std::pair<std::string, std::string>{"{nn}", two}, {"{n}", std::to_string(m.number)}}) {
                for (auto at = m.label.find(mark); at != std::string::npos; at = m.label.find(mark)) {
                    m.label.replace(at, mark.size(), text);
                }
            }
        }
        out.push_back(std::move(m));
    }
    return out;
}

std::vector<std::string> GfsMembers::names(const std::string& model) {
    std::vector<std::string> out;
    for (const auto& m : of(model)) {
        out.push_back(m.name);
    }
    return out;
}

std::vector<std::string> GfsMembers::keys(const std::string& model) {
    std::vector<std::string> out;
    for (const auto& m : of(model)) {
        out.push_back(m.key);
    }
    return out;
}

std::vector<GfsData::Want> GfsMembers::wants(const std::string& model, const std::string& prefix, const std::string& variable, const std::string& level, const std::string& forecast) {
    std::vector<GfsData::Want> out;
    for (const auto& m : of(model)) {
        out.push_back(GfsData::Want{prefix + m.key, variable, level, forecast, "", m.name});
    }
    return out;
}

std::vector<GfsData::Need> GfsMembers::needs(const std::string& model, const std::string& prefix, const std::string& variable, const std::string& level, int hour, const std::string& forecast) {
    std::vector<GfsData::Need> out;
    for (auto& want : wants(model, prefix, variable, level, forecast)) {
        out.push_back({hour, std::move(want)});
    }
    return out;
}

std::vector<GfsChart::PoolMember> GfsMembers::pool(const std::string& model) {
    std::vector<GfsChart::PoolMember> out;
    const auto * def = GfsModels::find(model);
    if (def == nullptr) {
        return out;
    }
    for (const auto& [source, letter] : def->ensemble.pool) {
        for (const auto& m : of(source)) {
            out.push_back({source, m.name, letter + (m.number < 10 ? "0" : "") + std::to_string(m.number)});
        }
    }
    return out;
}
