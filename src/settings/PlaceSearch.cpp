#include "settings/PlaceSearch.h"
#include <algorithm>
#include <cmath>
#include <future>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <QUrl>
#include "objects/URL.h"

namespace {
    string encoded(const string& text) {
        return QUrl::toPercentEncoding(QString::fromStdString(text)).toStdString();
    }

    bool valid(double lat, double lon) {
        return std::abs(lat) <= 90.0 && std::abs(lon) <= 180.0 && !(lat == 0.0 && lon == 0.0);
    }

    bool near(const PlaceSearch::Hit& a, const PlaceSearch::Hit& b) {
        const double dLat = std::abs(a.lat - b.lat) * 111.0;
        const double dLon = std::abs(a.lon - b.lon) * 111.0 * std::cos((a.lat + b.lat) / 2.0 * M_PI / 180.0);
        return dLat < 1.0 && dLon < 1.0;
    }
}

vector<PlaceSearch::Hit> PlaceSearch::parseWikipedia(const string& body) {
    vector<std::pair<int, Hit>> ranked;
    const auto pages = QJsonDocument::fromJson(QByteArray::fromStdString(body)).object().value("query").toObject().value("pages").toObject();
    for (auto it = pages.begin(); it != pages.end(); ++it) {
        const auto page = it.value().toObject();
        const auto coordinates = page.value("coordinates").toArray();
        if (coordinates.isEmpty()) {
            continue;
        }
        const auto c = coordinates.first().toObject();
        const double lat = c.value("lat").toDouble(), lon = c.value("lon").toDouble();
        const auto globe = c.value("globe").toString();
        if ((!globe.isEmpty() && globe != "earth") || !valid(lat, lon) || page.value("title").toString().isEmpty()) {
            continue;
        }
        ranked.push_back({page.value("index").toInt(99), Hit{page.value("title").toString().toStdString(), page.value("description").toString().toStdString(), lat, lon, "Wikipedia"}});
    }
    std::sort(ranked.begin(), ranked.end(), [] (const auto& a, const auto& b) { return a.first < b.first; });
    vector<Hit> hits;
    for (auto& r : ranked) {
        hits.push_back(std::move(r.second));
    }
    return hits;
}

vector<PlaceSearch::Hit> PlaceSearch::parseNominatim(const string& body) {
    vector<Hit> hits;
    const auto list = QJsonDocument::fromJson(QByteArray::fromStdString(body)).array();
    for (const auto& item : list) {
        const auto o = item.toObject();
        bool latOk = false, lonOk = false;
        const double lat = o.value("lat").toString().toDouble(&latOk), lon = o.value("lon").toString().toDouble(&lonOk);
        if (!latOk || !lonOk || !valid(lat, lon)) {
            continue;
        }
        const QStringList parts = o.value("display_name").toString().split(", ");
        QString name = o.value("name").toString();
        if (name.isEmpty() && !parts.isEmpty()) {
            name = parts.first();
        }
        if (name.isEmpty()) {
            continue;
        }
        // where it is, short: the first two parts of the address after the name, and the country when it is not among them
        QStringList rest = parts;
        if (!rest.isEmpty() && rest.first() == name) {
            rest.removeFirst();
        }
        QStringList detail = rest.mid(0, 2);
        if (!rest.isEmpty() && !detail.contains(rest.last())) {
            detail << rest.last();
        }
        hits.push_back(Hit{name.toStdString(), detail.join(", ").toStdString(), lat, lon, "OpenStreetMap"});
    }
    return hits;
}

vector<PlaceSearch::Hit> PlaceSearch::merge(const string& query, const vector<Hit>& wiki, const vector<Hit>& osm, size_t most) {
    const bool addressLike = std::any_of(query.begin(), query.end(), [] (unsigned char c) { return std::isdigit(c) != 0; });
    vector<Hit> ordered;
    if (addressLike) {
        ordered.assign(osm.begin(), osm.begin() + static_cast<long>(std::min<size_t>(5, osm.size())));
        if (ordered.empty()) {
            ordered.assign(wiki.begin(), wiki.begin() + static_cast<long>(std::min<size_t>(3, wiki.size())));
        }
    } else {
        ordered.assign(wiki.begin(), wiki.begin() + static_cast<long>(std::min<size_t>(3, wiki.size())));
        ordered.insert(ordered.end(), osm.begin(), osm.begin() + static_cast<long>(std::min<size_t>(4, osm.size())));
    }
    vector<Hit> out;
    for (const auto& hit : ordered) {
        if (std::none_of(out.begin(), out.end(), [&hit] (const Hit& seen) { return near(seen, hit); })) {
            out.push_back(hit);
        }
    }
    if (out.size() > most) {
        out.resize(most);
    }
    return out;
}

PlaceSearch::Result PlaceSearch::search(const string& query) {
    string q;
    for (const auto& word : QString::fromStdString(query).simplified().split(' ', Qt::SkipEmptyParts)) {
        q += (q.empty() ? "" : " ") + word.toStdString();
    }
    Result result;
    if (q.size() < 2) {
        return result;
    }
    const auto wikiUrl = "https://en.wikipedia.org/w/api.php?action=query&generator=search&gsrsearch=" + encoded(q) + "&gsrlimit=8&gsrnamespace=0&prop=coordinates%7Cdescription&colimit=max&format=json";
    const auto osmUrl = "https://nominatim.openstreetmap.org/search?q=" + encoded(q) + "&format=jsonv2&limit=5";
    auto wiki = std::async(std::launch::async, [wikiUrl] { return URL::getText(wikiUrl); });
    auto osm = std::async(std::launch::async, [osmUrl] { return URL::getText(osmUrl); });
    const auto wikiBody = wiki.get(), osmBody = osm.get();
    if (wikiBody.empty()) {
        result.failed.push_back("Wikipedia");
    }
    if (osmBody.empty()) {
        result.failed.push_back("OpenStreetMap");
    }
    result.hits = merge(q, parseWikipedia(wikiBody), parseNominatim(osmBody));
    return result;
}
