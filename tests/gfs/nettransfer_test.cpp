// NetManager::Transfer: a download made by a program outside the client is a row of the Network window, with its bytes, and can be stopped there
#include <cstdio>
#include "objects/NetManager.h"

static int failed = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAILED: %s (line %d)\n", #c, __LINE__); failed++; } } while (0)

int main() {
    int stops = 0;
    {
        NetManager::Transfer transfer{"https://example.org/build.pmtiles", "cut out by a tool", [&stops] { stops++; }};
        transfer.progress(1000, 5000);
        auto rows = NetManager::snapshot();
        CHECK(rows.size() == 1);
        CHECK(rows[0].url == "https://example.org/build.pmtiles" && rows[0].range == "cut out by a tool");
        CHECK(rows[0].received == 1000 && rows[0].total == 5000 && rows[0].started);
        // a stop by the url of another row does not reach it; the one by its own url and label does, once
        CHECK(NetManager::cancelMatching([] (const std::string& url, const std::string&, NetManager::Priority) { return url == "https://other"; }) == 0);
        CHECK(stops == 0);
        CHECK(NetManager::cancelMatching([] (const std::string& url, const std::string& range, NetManager::Priority) { return url == "https://example.org/build.pmtiles" && range == "cut out by a tool"; }) == 1);
        CHECK(NetManager::cancelMatching([] (const std::string&, const std::string&, NetManager::Priority) { return true; }) == 0);
        CHECK(stops == 1);
    }
    CHECK(NetManager::snapshot().empty());
    std::printf(failed == 0 ? "all network transfer tests passed\n" : "%d FAILED\n", failed);
    return failed == 0 ? 0 : 1;
}
