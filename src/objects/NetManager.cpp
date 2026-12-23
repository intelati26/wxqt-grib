// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#include "objects/NetManager.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <deque>
#include <map>
#include <set>
#include <memory>
#include <mutex>
#include <QCoreApplication>
#include <QEventLoop>
#include <QMetaObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include "objects/URL.h"
#include "util/Earthdata.h"
#include <QObject>
#include <QThread>
#include <QTimer>
#include <QUrl>
#include "common/GlobalVariables.h"
#include "objects/KnownIntermediates.h"
#include "util/Activity.h"
#include "util/NetPriority.h"
#include "util/OpenMeteoUsage.h"
#include "util/AppState.h"
#include "util/Utility.h"
#include "util/UtilityLog.h"

namespace {
    using Clock = std::chrono::steady_clock;

    // A caller waiting for an answer
    struct Waiter {
        std::mutex mutex;
        std::condition_variable done;
        bool finished{false};
        NetManager::Result result;
    };

    struct Entry {
        std::string key, url;
        QByteArray range, accept;
        NetManager::Priority priority;
        Clock::time_point asked;
        bool started{false};
        long long received{0}, total{-1};
        std::vector<std::shared_ptr<Waiter>> waiters;
        QNetworkReply * reply{nullptr};
        std::string host;
        int attempts{0};
        Clock::time_point notBefore{};          // a retry waits until then
        std::set<const void *> owners;          // the screens that wait on it (those with an owner)
        bool anonymous{false};                  // someone waits on it that no screen owns: it is never cancelled with a screen
        bool cancelled{false};
    };

    // how a host is treated: the gap between starting two requests, and how many may be going at once
    struct Policy {
        long long gapMs;
        int active;
    };
    Policy policyFor(const std::string& host) {
        if (host == "nomads.ncep.noaa.gov") {   // asks for a gap between requests (it answered a tight burst with truncated or failed ones)
            return {300, 4};
        }
        const auto ends = [&host] (const char * tail) {
            const std::string t{tail};
            return host.size() >= t.size() && host.compare(host.size() - t.size(), t.size(), t) == 0;
        };
        if (ends("amazonaws.com") || ends("googleapis.com") || ends("data.ecmwf.int") || ends("windows.net")) {   // the cloud buckets and ECMWF's server: the manager's own six connections per host are the limit
            return {0, 8};
        }
        return {300, 6};   // any other server keeps the gap the program always left between requests to one host (found live: a tight burst got truncated answers)
    }

    std::mutex tableMutex;
    std::map<std::string, std::shared_ptr<Entry>> table;               // everything queued or in flight, by url + range
    std::vector<std::shared_ptr<Entry>> pending;                       // not started
    std::map<std::string, std::pair<int, Clock::time_point>> hosts;    // active requests and the earliest next start
    std::map<std::string, std::pair<Clock::time_point, long long>> strained;   // a host that answered 429 / 503: the gap it is given and until when
    NetManager::Totals counts;
    std::atomic<bool> stopped{false};

    void finish(const std::shared_ptr<Entry>& entry, NetManager::Result result) {
        for (const auto& w : entry->waiters) {
            const std::lock_guard lock{w->mutex};
            w->result = result;
            w->finished = true;
            w->done.notify_all();
        }
        entry->waiters.clear();
    }

    QString userAgent() {
        const auto email = Utility::readPref("CONTACT_EMAIL", "");
        auto agent = QString::fromStdString(GlobalVariables::appName);
        if (!email.empty()) {
            agent += " " + QString::fromStdString(email);
        }
        return agent;
    }

    // lives on the network thread
    class Pump : public QObject {
    public:
        void kick() {
            if (!manager) {
                manager = new QNetworkAccessManager{this};
            }
            std::vector<std::shared_ptr<Entry>> toStart;
            long long wakeMs = -1;
            {
                const std::lock_guard lock{tableMutex};
                std::stable_sort(pending.begin(), pending.end(), [] (const auto& a, const auto& b) {
                    return a->priority != b->priority ? a->priority < b->priority : a->asked < b->asked;
                });
                const auto now = Clock::now();
                for (auto it = pending.begin(); it != pending.end();) {
                    const auto& entry = *it;
                    auto& host = hosts[entry->host];
                    auto policy = policyFor(entry->host);
                    if (const auto s = strained.find(entry->host); s != strained.end() && now < s->second.first) {   // a host that is struggling is asked less often
                        policy.gapMs = std::max(policy.gapMs, s->second.second);
                    }
                    if (now < entry->notBefore) {   // a retry waits out its delay
                        const auto wait = std::chrono::duration_cast<std::chrono::milliseconds>(entry->notBefore - now).count() + 1;
                        wakeMs = wakeMs < 0 ? wait : std::min<long long>(wakeMs, wait);
                        ++it;
                        continue;
                    }
                    if (host.first >= policy.active) {
                        ++it;
                        continue;
                    }
                    if (now < host.second) {   // inside the host's gap: come back when it ends
                        const auto wait = std::chrono::duration_cast<std::chrono::milliseconds>(host.second - now).count() + 1;
                        wakeMs = wakeMs < 0 ? wait : std::min<long long>(wakeMs, wait);
                        ++it;
                        continue;
                    }
                    host.first++;
                    host.second = now + std::chrono::milliseconds(policy.gapMs);
                    entry->started = true;
                    toStart.push_back(entry);
                    it = pending.erase(it);
                }
            }
            for (const auto& entry : toStart) {
                start(entry);
            }
            if (wakeMs >= 0) {
                QTimer::singleShot(static_cast<int>(wakeMs), this, [this] { kick(); });
            }
        }
        void abortAll() {
            std::vector<std::shared_ptr<Entry>> live;
            {
                const std::lock_guard lock{tableMutex};
                for (const auto& [key, entry] : table) {
                    live.push_back(entry);
                }
                pending.clear();
            }
            for (const auto& entry : live) {
                if (entry->reply) {
                    entry->reply->abort();   // finished() follows and completes the waiters
                } else {
                    {
                        const std::lock_guard lock{tableMutex};
                        table.erase(entry->key);
                    }
                    finish(entry, {});
                }
            }
        }

    private:
        void start(const std::shared_ptr<Entry>& entry) {
            QNetworkRequest request{QUrl{QString::fromStdString(entry->url)}};
            request.setHeader(QNetworkRequest::UserAgentHeader, userAgent());
            request.setTransferTimeout(30000);   // a transfer that makes no progress for 30 s is given up (a large download that keeps coming is fine)
            request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
            if (KnownIntermediates::needed(request.url())) {
                request.setSslConfiguration(KnownIntermediates::configuration());
            }
            if (!entry->range.isEmpty()) {
                request.setRawHeader(QByteArray{"Range"}, entry->range);
            }
            if (const auto login = Earthdata::authorizationFor(entry->url); !login.isEmpty()) {   // the person's own NASA token, to NASA's hosts only
                request.setRawHeader(QByteArray{"Authorization"}, login);
            }
            if (!entry->accept.isEmpty()) {
                request.setRawHeader(QByteArray{"Accept"}, entry->accept);
            }
            OpenMeteoUsage::record(entry->url);   // (a try that is made again counts again: the service counts what it is sent)
            auto * reply = manager->get(request);
            entry->reply = reply;
            QObject::connect(reply, &QNetworkReply::downloadProgress, this, [entry, reply] (qint64 got, qint64 total) {
                {
                    const std::lock_guard lock{tableMutex};
                    entry->received = got;
                    entry->total = total;
                }
                // an answer is held in memory whole: one past the limit (nothing the program asks for is near it) is a mistake of the server's or an attack, and is dropped
                if ((got > URL::maxAnswerBytes || total > URL::maxAnswerBytes) && !reply->property("tooLarge").toBool()) {
                    reply->setProperty("tooLarge", true);
                    reply->abort();
                }
            });
            QObject::connect(reply, &QNetworkReply::finished, this, [this, entry, reply] {
                NetManager::Result result;
                const bool tooLarge = reply->property("tooLarge").toBool();
                result.bytes = tooLarge ? QByteArray{} : reply->readAll();
                result.status = tooLarge ? 413 : reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();   // (413: not tried again)
                result.lastModified = reply->header(QNetworkRequest::LastModifiedHeader).toDateTime();
                const auto retryAfter = reply->rawHeader("Retry-After").toInt();
                // the status line came but the answer did not finish (the connection closed or stalled part way): a piece of a file is never handed over as the file. No answer, so tried again
                if (!tooLarge && result.status >= 200 && result.status < 300 && reply->error() != QNetworkReply::NoError) {
                    result = {};
                }
                reply->deleteLater();
                entry->reply = nullptr;
                // a failure that may pass (no answer, too many requests, a server that is busy): tried again after a wait, the host asked less often for a while
                const bool transient = result.status == 0 || result.status == 429 || result.status == 502 || result.status == 503 || result.status == 504;
                bool again = false;
                {
                    const std::lock_guard lock{tableMutex};
                    auto& host = hosts[entry->host];
                    host.first = std::max(0, host.first - 1);
                    if (transient && !entry->cancelled && !stopped && !AppState::quitting && entry->attempts < 2) {
                        const long long delayMs = retryAfter > 0 ? std::min(retryAfter, 10) * 1000LL : 600LL << entry->attempts;
                        entry->attempts++;
                        entry->started = false;
                        entry->received = 0;
                        entry->notBefore = Clock::now() + std::chrono::milliseconds(delayMs);
                        if (result.status == 429 || result.status == 503) {
                            strained[entry->host] = {Clock::now() + std::chrono::seconds(60), std::max(500LL, policyFor(entry->host).gapMs * 2)};
                        }
                        pending.push_back(entry);
                        counts.retried++;
                        again = true;
                    } else {
                        table.erase(entry->key);
                        counts.requests++;
                        counts.bytes += result.bytes.size();
                    }
                }
                if (!again) {
                    finish(entry, entry->cancelled ? NetManager::Result{} : std::move(result));
                }
                kick();   // a slot is free (or the retry is due)
            });
        }
        QNetworkAccessManager * manager{nullptr};
    };

    QThread * netThread{nullptr};
    Pump * pump{nullptr};
    std::once_flag started;

    void ensureThread() {
        std::call_once(started, [] {
            netThread = new QThread;
            netThread->setObjectName("wxqt-network");
            pump = new Pump;
            pump->moveToThread(netThread);
            netThread->start();
            if (QCoreApplication::instance()) {
                QObject::connect(QCoreApplication::instance(), &QCoreApplication::aboutToQuit, [] { NetManager::shutdown(); });
            }
        });
    }

    void kickLater() {
        QMetaObject::invokeMethod(pump, [] { pump->kick(); }, Qt::QueuedConnection);
    }
}

bool NetManager::enabled() {
    if (const auto env = qgetenv("WXQT_NETMANAGER"); !env.isEmpty()) {   // for comparing: WXQT_NETMANAGER=0 is the old path
        return env != "0";
    }
    return Utility::readPref("NETMANAGER", "true").compare(0, 1, "t") == 0;
}

NetManager::Scope::Scope(Priority priority) : before{static_cast<Priority>(NetPriority::current)} {
    NetPriority::current = static_cast<int>(priority);
}

NetManager::Scope::~Scope() {
    NetPriority::current = static_cast<int>(before);
}

NetManager::Result NetManager::get(const std::string& url, const QByteArray& range, Priority priority, const QByteArray& accept) {
    if (AppState::quitting || stopped) {
        return {};
    }
    if (priority == Priority::Visible) {
        priority = static_cast<Priority>(NetPriority::current);   // the thread's own say, when it has one (passed on to the threads it starts: util/NetPriority.h)
    }
    if (qEnvironmentVariableIsSet("WXQT_NETLOG")) {   // WXQT_NETLOG=1: each request and its priority, to stderr
        std::fprintf(stderr, "net %s %s %s\n", priority == Priority::Visible ? "visible" : priority == Priority::Ahead ? "ahead" : "background", url.c_str(), range.constData());
    }
    const Activity::Download counted{url};   // shows on the screens' activity indicator while the request is waiting or in flight
    ensureThread();
    auto waiter = std::make_shared<Waiter>();
    const std::string key = url + "|" + range.toStdString() + "|" + accept.toStdString();
    {
        const std::lock_guard lock{tableMutex};
        const auto found = table.find(key);
        if (found != table.end()) {   // the same request is already queued or going: wait on it (and let it go sooner if this caller needs it sooner)
            found->second->waiters.push_back(waiter);
            if (NetPriority::owner) {
                found->second->owners.insert(NetPriority::owner);
            } else {
                found->second->anonymous = true;
            }
            if (priority < found->second->priority) {
                found->second->priority = priority;
            }
            counts.reused++;
        } else {
            auto entry = std::make_shared<Entry>();
            entry->key = key;
            entry->url = url;
            entry->range = range;
            entry->accept = accept;
            entry->priority = priority;
            entry->asked = Clock::now();
            entry->host = QUrl{QString::fromStdString(url)}.host().toStdString();
            entry->waiters.push_back(waiter);
            if (NetPriority::owner) {
                entry->owners.insert(NetPriority::owner);
            } else {
                entry->anonymous = true;
            }
            table[key] = entry;
            pending.push_back(entry);
        }
    }
    kickLater();
    if (QCoreApplication::instance() && QThread::currentThread() == QCoreApplication::instance()->thread()) {   // the interface thread: wait with its event loop running
        QEventLoop loop;
        QTimer poll;
        QObject::connect(&poll, &QTimer::timeout, &loop, [&] {
            const std::lock_guard lock{waiter->mutex};
            if (waiter->finished || AppState::quitting) {
                loop.quit();
            }
        });
        poll.start(15);
        loop.exec();
        const std::lock_guard lock{waiter->mutex};
        return waiter->finished ? waiter->result : Result{};
    }
    std::unique_lock lock{waiter->mutex};
    while (!waiter->finished) {
        waiter->done.wait_for(lock, std::chrono::milliseconds(500));
        if (AppState::quitting) {   // the program is closing: do not hold it up
            return {};
        }
    }
    return waiter->result;
}

int NetManager::cancelQueued(Priority fromPriority) {
    std::vector<std::shared_ptr<Entry>> dropped;
    {
        const std::lock_guard lock{tableMutex};
        for (auto it = pending.begin(); it != pending.end();) {
            if ((*it)->priority >= fromPriority) {
                dropped.push_back(*it);
                table.erase((*it)->key);
                it = pending.erase(it);
            } else {
                ++it;
            }
        }
    }
    {
        const std::lock_guard lock{tableMutex};
        counts.cancelled += static_cast<long long>(dropped.size());
    }
    for (const auto& entry : dropped) {
        finish(entry, {});
    }
    return static_cast<int>(dropped.size());
}

int NetManager::cancelOwner(const void * owner) {
    std::vector<std::shared_ptr<Entry>> dropped, abort;
    {
        const std::lock_guard lock{tableMutex};
        for (const auto& [key, entry] : table) {
            if (!entry->owners.erase(owner) || entry->anonymous || !entry->owners.empty()) {
                continue;   // not this screen's, or someone else still waits on it
            }
            entry->cancelled = true;
            (entry->started ? abort : dropped).push_back(entry);
        }
        for (const auto& entry : dropped) {
            table.erase(entry->key);
            pending.erase(std::remove(pending.begin(), pending.end(), entry), pending.end());
        }
        counts.cancelled += static_cast<long long>(dropped.size() + abort.size());
    }
    for (const auto& entry : dropped) {
        finish(entry, {});
    }
    if (!abort.empty() && pump) {
        QMetaObject::invokeMethod(pump, [abort] {
            for (const auto& entry : abort) {
                if (entry->reply) {
                    entry->reply->abort();   // finished() follows: the waiters get an empty answer
                }
            }
        }, Qt::QueuedConnection);
    }
    return static_cast<int>(dropped.size() + abort.size());
}

namespace {
    struct ExternalEntry {
        std::string url, label;
        std::function<void()> stop;
        long long received{0}, total{-1};
        Clock::time_point asked{Clock::now()};
    };
    std::mutex externalMutex;
    std::vector<std::shared_ptr<ExternalEntry>> externals;
}

struct NetManager::Transfer::Impl {
    std::shared_ptr<ExternalEntry> entry;
};

NetManager::Transfer::Transfer(const std::string& url, const std::string& label, std::function<void()> stop) : impl(std::make_shared<Impl>()) {
    impl->entry = std::make_shared<ExternalEntry>();
    impl->entry->url = url;
    impl->entry->label = label;
    impl->entry->stop = std::move(stop);
    const std::lock_guard lock{externalMutex};
    externals.push_back(impl->entry);
}

NetManager::Transfer::~Transfer() {
    const std::lock_guard lock{externalMutex};
    externals.erase(std::remove(externals.begin(), externals.end(), impl->entry), externals.end());
}

void NetManager::Transfer::progress(long long received, long long total) {
    const std::lock_guard lock{externalMutex};
    impl->entry->received = received;
    impl->entry->total = total;
}

int NetManager::cancelMatching(const std::function<bool(const std::string&, const std::string&, Priority)>& match) {
    int externalStopped = 0;
    {
        std::vector<std::function<void()>> stops;
        {
            const std::lock_guard lock{externalMutex};
            for (const auto& e : externals) {
                if (e->stop && match(e->url, e->label, Priority::Background)) {
                    stops.push_back(std::move(e->stop));
                    e->stop = nullptr;   // (once)
                }
            }
        }
        for (const auto& stop : stops) {
            stop();
            externalStopped++;
        }
    }
    std::vector<std::shared_ptr<Entry>> dropped, abort;
    {
        const std::lock_guard lock{tableMutex};
        for (const auto& [key, entry] : table) {
            if (entry->cancelled || !match(entry->url, entry->range.toStdString(), entry->priority)) {
                continue;
            }
            entry->cancelled = true;
            (entry->started ? abort : dropped).push_back(entry);
        }
        for (const auto& entry : dropped) {
            table.erase(entry->key);
            pending.erase(std::remove(pending.begin(), pending.end(), entry), pending.end());
        }
        counts.cancelled += static_cast<long long>(dropped.size() + abort.size());
    }
    for (const auto& entry : dropped) {
        finish(entry, {});
    }
    if (!abort.empty() && pump) {
        QMetaObject::invokeMethod(pump, [abort] {
            for (const auto& entry : abort) {
                if (entry->reply) {
                    entry->reply->abort();
                }
            }
        }, Qt::QueuedConnection);
    }
    return externalStopped + static_cast<int>(dropped.size() + abort.size());
}

void NetManager::trackOwner(QObject * owner) {
    static std::mutex mutex;
    static std::set<const void *> known;
    {
        const std::lock_guard lock{mutex};
        if (!known.insert(owner).second) {
            return;
        }
    }
    QObject::connect(owner, &QObject::destroyed, [owner] {
        cancelOwner(owner);
        const std::lock_guard lock{mutex};
        known.erase(owner);
    });
}

std::vector<NetManager::Row> NetManager::snapshot() {
    std::vector<Row> rows;
    const std::lock_guard lock{tableMutex};
    const auto now = Clock::now();
    for (const auto& [key, entry] : table) {
        rows.push_back({entry->url, entry->range.toStdString(), entry->priority, entry->started, entry->received, entry->total,
                        std::chrono::duration<double>(now - entry->asked).count(), static_cast<int>(entry->waiters.size()), entry->attempts});
    }
    {
        const std::lock_guard external{externalMutex};
        for (const auto& e : externals) {
            rows.push_back({e->url, e->label, Priority::Background, true, e->received, e->total, std::chrono::duration<double>(now - e->asked).count(), 1, 0});
        }
    }
    return rows;
}

NetManager::Totals NetManager::totals() {
    const std::lock_guard lock{tableMutex};
    return counts;
}

void NetManager::shutdown() {
    if (stopped.exchange(true) || !netThread) {
        return;
    }
    QMetaObject::invokeMethod(pump, [] { pump->abortAll(); }, Qt::BlockingQueuedConnection);
    netThread->quit();
    netThread->wait(3000);
}
