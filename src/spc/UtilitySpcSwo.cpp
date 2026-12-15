// *****************************************************************************
// * Copyright (c) 2020, 2021, 2022, 2023, 2024 joshua.tee@gmail.com. All rights reserved.
// *
// * Refer to the COPYING file of the official project for license.
// *****************************************************************************

#include "UtilitySpcSwo.h"
#include <cctype>
#include <chrono>
#include <cstdlib>
#include <mutex>
#include <regex>
#include "common/GlobalVariables.h"
#include "util/To.h"
#include "util/UtilityIO.h"
#include "util/UtilityList.h"
#include "util/UtilityString.h"

vector<string> UtilitySpcSwo::getSwoStateUrl(string state, int dayInt) {
    auto day = To::string(dayInt);
    switch (dayInt) {
        case 1:
        case 2:
            return {GlobalVariables::nwsSPCwebsitePrefix + "/partners/outlooks/state/images/" + state + "_swody" + day + ".png",
                        GlobalVariables::nwsSPCwebsitePrefix + "/partners/outlooks/state/images/" + state + "_swody" + day + "_TORN.png",
                        GlobalVariables::nwsSPCwebsitePrefix + "/partners/outlooks/state/images/" + state + "_swody" + day + "_HAIL.png",
                        GlobalVariables::nwsSPCwebsitePrefix + "/partners/outlooks/state/images/" + state + "_swody" + day + "_WIND.png"};
        case 3:
            return {
                GlobalVariables::nwsSPCwebsitePrefix + "/partners/outlooks/state/images/" + state + "_swody" + day + ".png",
                GlobalVariables::nwsSPCwebsitePrefix + "/partners/outlooks/state/images/" + state + "_swody" + day + "_PROB.png"};
        case 4:
        case 5:
        case 6:
        case 7:
        case 8:
        case 48:
            return {
                    GlobalVariables::nwsSPCwebsitePrefix + "/partners/outlooks/state/images/" + state + "_swody" + "4" + "_PROB.png",
                    GlobalVariables::nwsSPCwebsitePrefix + "/partners/outlooks/state/images/" + state + "_swody" + "5" + "_PROB.png",
                    GlobalVariables::nwsSPCwebsitePrefix + "/partners/outlooks/state/images/" + state + "_swody" + "6" + "_PROB.png",
                    GlobalVariables::nwsSPCwebsitePrefix + "/partners/outlooks/state/images/" + state + "_swody" + "7" + "_PROB.png",
                    GlobalVariables::nwsSPCwebsitePrefix + "/partners/outlooks/state/images/" + state + "_swody" + "8" + "_PROB.png"};
        default:
            return {};
    }
}

// the time of the issuance the Day 4-8 page shows ("1000", "2130"): its script names the pictures "day4prob_1000.png"; kept for ten minutes (the outlook comes twice a day)
string UtilitySpcSwo::day48Issuance() {
    static std::mutex lock;
    static string stamp;
    static std::chrono::steady_clock::time_point at;
    std::lock_guard<std::mutex> guard{lock};
    const auto now = std::chrono::steady_clock::now();
    if (!stamp.empty() && now - at < std::chrono::minutes{10}) {
        return stamp;
    }
    const auto html = UtilityIO::getHtml(GlobalVariables::nwsSPCwebsitePrefix + "/products/outlook/day48otlk.html");
    std::smatch m;
    if (std::regex_search(html, m, std::regex{"prob_([0-9]{4})\\.(?:png|gif)"})) {
        stamp = m[1].str();
        at = now;
    }
    return stamp;
}

string UtilitySpcSwo::getImageUrlsDays48(int day) {
    const auto stamp = day48Issuance();   // (the picture of an issuance has its own address, so a picture kept from the morning is not shown in the evening)
    return GlobalVariables::nwsSPCwebsitePrefix + "/products/outlook/day" + To::string(day) + "prob" + (stamp.empty() ? "" : "_" + stamp) + ".png";
}

vector<string> UtilitySpcSwo::getImageUrls(int day) {
    vector<string> urls;
    if (day == 48) {
        for (auto dayInt : range2(4, 9)) {
            urls.push_back(getImageUrlsDays48(dayInt));
        }
        return urls;
    }
    const auto html = UtilityIO::getHtml(GlobalVariables::nwsSPCwebsitePrefix + "/products/outlook/day" + To::string(day) + "otlk.html");
    const auto time = UtilityString::parse(html, "show_tab\\(.otlk_([0-9]{4}).\\)");
    if (day == 1 || day == 2) {
        auto baseUrl = GlobalVariables::nwsSPCwebsitePrefix + "/products/outlook/day" + To::string(day) + "probotlk_";
        urls.push_back(GlobalVariables::nwsSPCwebsitePrefix + "/products/outlook/day" + To::string(day) + "otlk_" + time + ".png");
        for (const auto& urlEnd : {"_torn.png", "_hail.png", "_wind.png"}) {
            urls.push_back(baseUrl + time + urlEnd);
        }
    } else {
        for (const auto& urlEnd : {"otlk_", "prob_"}) {
            urls.push_back(GlobalVariables::nwsSPCwebsitePrefix + "/products/outlook/day" + To::string(day) + urlEnd + time + ".png");
        }
    }
    return urls;
}

namespace {
    string cleanCell(string s) {
        static const std::regex tags{"<[^>]*>"};
        s = std::regex_replace(s, tags, "");
        for (const auto& [from, to] : std::vector<std::pair<string, string>>{{"&nbsp;", " "}, {"&amp;", "&"}}) {
            for (size_t at = s.find(from); at != string::npos; at = s.find(from, at + to.size())) {
                s.replace(at, from.size(), to);
            }
        }
        const auto first = s.find_first_not_of(" \t\r\n");
        const auto last = s.find_last_not_of(" \t\r\n");
        return first == string::npos ? string{} : s.substr(first, last - first + 1);
    }
}

vector<string> UtilitySpcSwo::riskTableFiles(const string& html) {
    vector<string> files;
    const std::regex pattern{"tbl[A-Za-z]* = \"\\./([A-Za-z0-9_]+_SItable\\.html)\""};
    for (auto it = std::sregex_iterator(html.begin(), html.end(), pattern); it != std::sregex_iterator(); ++it) {
        files.push_back((*it)[1].str());
    }
    return files;
}

SpcRiskTable UtilitySpcSwo::parseRiskTable(const string& html) {
    SpcRiskTable table;
    const std::regex rowPattern{"<tr[^>]*>(.*?)</tr>", std::regex::icase};
    const std::regex cellPattern{"<td[^>]*>(.*?)</td>", std::regex::icase};
    bool header = true;
    string flat;
    for (const char ch : html) {
        flat += (ch == '\n' || ch == '\r') ? ' ' : ch;
    }
    for (auto row = std::sregex_iterator(flat.begin(), flat.end(), rowPattern); row != std::sregex_iterator(); ++row) {
        const auto inner = (*row)[1].str();
        vector<string> cells;
        for (auto cell = std::sregex_iterator(inner.begin(), inner.end(), cellPattern); cell != std::sregex_iterator(); ++cell) {
            cells.push_back(cleanCell((*cell)[1].str()));
        }
        if (cells.empty()) {
            continue;
        }
        if (header) {
            table.columns = cells;
            table.title = cells[0];
            header = false;
        } else {
            table.rows.push_back(cells);
        }
    }
    return table;
}

vector<string> UtilitySpcSwo::highestRow(const SpcRiskTable& table) {
    static const vector<string> order{"TSTM", "MARGINAL", "SLIGHT", "ENHANCED", "MODERATE", "HIGH"};
    vector<string> best;
    double bestRank = -1.0;
    for (const auto& row : table.rows) {
        if (row.size() < 2) {
            continue;   // "No Risk Areas Forecast"
        }
        double rank = -1.0;
        for (size_t i = 0; i < order.size(); i++) {
            if (row[0] == order[i]) {
                rank = static_cast<double>(i);
            }
        }
        if (rank < 0 && row[0].find('%') != string::npos) {
            rank = std::atof(row[0].c_str());   // "15 %"
        }
        if (rank > bestRank) {
            bestRank = rank;
            best = row;
        }
    }
    return best;
}

string UtilitySpcSwo::highestRisk(const SpcRiskTable& table) {
    const auto row = highestRow(table);
    return row.empty() ? string{} : row[0];
}

string UtilitySpcSwo::riskColor(const string& label) {
    static const vector<std::pair<string, string>> colors{
        {"TSTM", "#C1E9C1"}, {"MARGINAL", "#66A366"}, {"SLIGHT", "#FFE066"}, {"ENHANCED", "#FFA366"}, {"MODERATE", "#E06666"}, {"HIGH", "#EE99EE"},
        {"15", "#FFE066"}, {"30", "#FFA366"}};
    for (const auto& [name, color] : colors) {
        if (label == name || (label.size() > 2 && label.compare(0, name.size(), name) == 0 && std::isdigit(static_cast<unsigned char>(name[0])) && label[name.size()] == ' ')) {
            return color;
        }
    }
    return {};
}

string UtilitySpcSwo::riskTableHtml(const SpcRiskTable& table) {
    string html = "<table cellspacing='0' cellpadding='4' border='1'>";
    html += "<tr>";
    for (const auto& column : table.columns) {
        html += "<th>" + column + "</th>";
    }
    html += "</tr>";
    for (const auto& row : table.rows) {
        html += "<tr>";
        if (row.size() == 1) {
            html += "<td colspan='" + std::to_string(std::max<size_t>(table.columns.size(), 1)) + "'>" + row[0] + "</td>";
        } else {
            for (size_t i = 0; i < row.size(); i++) {
                html += string{i == 0 ? "<td><b>" : (i == 3 ? "<td>" : "<td align='right'>")} + row[i] + (i == 0 ? "</b></td>" : "</td>");
            }
        }
        html += "</tr>";
    }
    return html + "</table>";
}
