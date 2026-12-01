#ifndef PLACESEARCH_H
#define PLACESEARCH_H

#include <string>
#include <vector>

using std::string;
using std::vector;

// Finds a place by name from Wikipedia (landmarks, nicknames and earlier names: "buffalo bills stadium") and OpenStreetMap's Nominatim (towns, zip codes, addresses).
// Only the typed text is sent, and only on an explicit search (never while typing). Blocking: call it from a worker thread.
namespace PlaceSearch {
    struct Hit {
        string name;     // what to save the place under
        string detail;   // where it is, short
        double lat = 0.0;
        double lon = 0.0;
        string source;   // "Wikipedia" or "OpenStreetMap"
    };
    struct Result {
        vector<Hit> hits;
        vector<string> failed;   // the services that could not be reached ("no results" and "no network" read differently)
    };
    Result search(const string& query);
    // the two services' answers (JSON text) as hits, and merged into one short list: a match within about a kilometre of one already listed is dropped, a query with a digit in it
    // (a zip code, an address) lists OpenStreetMap's alone (Wikipedia's matches for numbers are noise), any other Wikipedia first
    vector<Hit> parseWikipedia(const string& body);
    vector<Hit> parseNominatim(const string& body);
    vector<Hit> merge(const string& query, const vector<Hit>& wiki, const vector<Hit>& osm, size_t most = 6);
}

#endif  // PLACESEARCH_H
