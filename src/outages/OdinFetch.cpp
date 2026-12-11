// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

// OdinOutages::fetch: the network half (the parsing is in OdinOutages.cpp, which the tests build without it)

#include <ctime>
#include <mutex>
#include "objects/URL.h"
#include "outages/OdinOutages.h"

std::shared_ptr<const OdinOutages::Snapshot> OdinOutages::fetch() {
    static std::mutex mutex;
    static std::shared_ptr<const Snapshot> kept;
    static std::time_t keptAt = 0;
    std::lock_guard lock{mutex};   // (a second asker waits for the read under way and shares it)
    if (kept != nullptr && kept->ok && std::time(nullptr) - keptAt < 120) {
        return kept;
    }
    auto s = std::make_shared<Snapshot>();
    s->read = QDateTime::currentDateTimeUtc();
    const auto counties = URL::getBytes(std::string{feedPage} + "/odi?format=json&view=county");
    const auto status = URL::getBytes(std::string{feedPage} + "/odi/status");
    std::string error;
    if (counties.isEmpty()) {
        s->error = "ODIN (odin.ornl.gov) did not answer";
    } else if (!parseCounties(counties, s->counties, error)) {
        s->error = error;
    } else {
        if (!parseStatus(status, s->utilities, error)) {
            s->error = error;   // (the counties still stand: the list only says who reports)
        }
        combine(*s);
        s->ok = true;
    }
    if (s->ok || kept == nullptr) {
        kept = s;
        keptAt = std::time(nullptr);
    }
    return s->ok ? kept : s;
}
