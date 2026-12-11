// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#include "outages/OdinOutages.h"
#include <algorithm>
#include <map>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTimeZone>

namespace {
    QDateTime timeOf(const QString& iso) {
        auto t = QDateTime::fromString(iso, Qt::ISODateWithMs);
        if (!t.isValid()) {
            t = QDateTime::fromString(iso, Qt::ISODate);
        }
        return t.isValid() ? t.toUTC() : QDateTime{};
    }

    long number(const QJsonValue& v) {
        if (v.isDouble()) {
            return static_cast<long>(v.toDouble());
        }
        if (v.isString()) {
            return v.toString().toLong();
        }
        return 0;
    }
}

std::string OdinOutages::stateOf(const std::string& fips) {
    static const std::map<std::string, std::string> states{
        {"01", "AL"}, {"02", "AK"}, {"04", "AZ"}, {"05", "AR"}, {"06", "CA"}, {"08", "CO"}, {"09", "CT"}, {"10", "DE"}, {"11", "DC"}, {"12", "FL"}, {"13", "GA"}, {"15", "HI"},
        {"16", "ID"}, {"17", "IL"}, {"18", "IN"}, {"19", "IA"}, {"20", "KS"}, {"21", "KY"}, {"22", "LA"}, {"23", "ME"}, {"24", "MD"}, {"25", "MA"}, {"26", "MI"}, {"27", "MN"},
        {"28", "MS"}, {"29", "MO"}, {"30", "MT"}, {"31", "NE"}, {"32", "NV"}, {"33", "NH"}, {"34", "NJ"}, {"35", "NM"}, {"36", "NY"}, {"37", "NC"}, {"38", "ND"}, {"39", "OH"},
        {"40", "OK"}, {"41", "OR"}, {"42", "PA"}, {"44", "RI"}, {"45", "SC"}, {"46", "SD"}, {"47", "TN"}, {"48", "TX"}, {"49", "UT"}, {"50", "VT"}, {"51", "VA"}, {"53", "WA"},
        {"54", "WV"}, {"55", "WI"}, {"56", "WY"}, {"60", "AS"}, {"66", "GU"}, {"69", "MP"}, {"72", "PR"}, {"78", "VI"}};
    const auto found = fips.size() >= 2 ? states.find(fips.substr(0, 2)) : states.end();
    return found == states.end() ? std::string{} : found->second;
}

bool OdinOutages::parseCounties(const QByteArray& json, std::vector<County>& out, std::string& error) {
    out.clear();
    const auto document = QJsonDocument::fromJson(json);
    if (!document.isObject() || !document.object().value("outage").isArray()) {
        error = "ODIN's county feed could not be read";
        return false;
    }
    std::map<std::string, County> byCounty;
    for (const auto& item : document.object().value("outage").toArray()) {
        const auto row = item.toObject();
        const auto fips = row.value("communityDescriptor").toString().trimmed().toStdString();
        const long customers = number(row.value("metersAffected"));
        if (fips.size() != 5 || customers <= 0) {
            continue;
        }
        UtilityShare share;
        share.customers = customers;
        for (const auto& n : row.value("names").toArray()) {
            const auto name = n.toObject();
            if (name.value("nameType").toString() == "UtilityName") {
                share.name = name.value("name").toString().toStdString();
            } else if (name.value("nameType").toString() == "UtilityId") {
                share.eiaId = name.value("name").toString().toStdString();
            }
        }
        auto& county = byCounty[fips];
        county.fips = fips;
        county.customers += customers;
        const auto same = std::find_if(county.utilities.begin(), county.utilities.end(), [&share] (const UtilityShare& u) { return u.eiaId == share.eiaId && u.name == share.name; });
        if (same != county.utilities.end()) {
            same->customers += customers;
        } else {
            county.utilities.push_back(std::move(share));
        }
    }
    for (auto& [fips, county] : byCounty) {
        std::sort(county.utilities.begin(), county.utilities.end(), [] (const UtilityShare& a, const UtilityShare& b) { return a.customers > b.customers; });
        out.push_back(std::move(county));
    }
    std::sort(out.begin(), out.end(), [] (const County& a, const County& b) { return a.customers != b.customers ? a.customers > b.customers : a.fips < b.fips; });
    return true;
}

bool OdinOutages::parseStatus(const QByteArray& json, std::vector<Utility>& out, std::string& error) {
    out.clear();
    const auto document = QJsonDocument::fromJson(json);
    if (!document.isArray()) {
        error = "ODIN's list of utilities could not be read";
        return false;
    }
    for (const auto& item : document.array()) {
        const auto row = item.toObject();
        Utility u;
        u.name = row.value("name").toString().trimmed().toStdString();
        u.eiaId = row.value("eiaId").toString().toStdString();
        if (u.eiaId.empty() && row.value("eiaId").isDouble()) {
            u.eiaId = std::to_string(static_cast<long>(row.value("eiaId").toDouble()));
        }
        u.resolution = row.value("dataResolution").toString().toStdString();
        u.vendor = row.value("vendor").toString().toStdString();
        u.received = timeOf(row.value("receivedDate").toString());
        u.customers = number(row.value("totalOutages"));   // (customers out, not outages: it matches the county feed's sum)
        u.error = row.value("hasError").toBool();
        if (!u.name.empty()) {
            out.push_back(std::move(u));
        }
    }
    std::sort(out.begin(), out.end(), [] (const Utility& a, const Utility& b) { return a.customers != b.customers ? a.customers > b.customers : a.name < b.name; });
    return true;
}

void OdinOutages::combine(Snapshot& s) {
    std::map<std::string, int> counties;   // by EIA number (or name)
    s.customers = 0;
    for (const auto& c : s.counties) {
        s.customers += c.customers;
        for (const auto& u : c.utilities) {
            counties[u.eiaId.empty() ? u.name : u.eiaId]++;
        }
    }
    for (auto& u : s.utilities) {
        const auto found = counties.find(u.eiaId.empty() ? u.name : u.eiaId);
        u.counties = found == counties.end() ? 0 : found->second;
    }
}

std::set<std::string> OdinOutages::Snapshot::reportingIds(int minutes) const {
    std::set<std::string> ids;
    const auto since = read.addSecs(-60LL * minutes);
    for (const auto& u : utilities) {
        if (!u.eiaId.empty() && u.received.isValid() && u.received >= since) {
            ids.insert(u.eiaId);
        }
    }
    return ids;
}

int OdinOutages::Snapshot::reportingWithin(int minutes) const {
    const auto since = read.addSecs(-60LL * minutes);
    return static_cast<int>(std::count_if(utilities.begin(), utilities.end(), [&since] (const Utility& u) { return u.received.isValid() && u.received >= since; }));
}
