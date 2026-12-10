// *****************************************************************************
// * Copyright (c) 2020, 2021, 2022, 2023, 2024 joshua.tee@gmail.com. All rights reserved.
// *
// * Refer to the COPYING file of the official project for license.
// *****************************************************************************

#include "objects/FutureVoid.h"
#include <QtConcurrent/QtConcurrent>
#include "util/AppState.h"
#include "util/Activity.h"
#include "util/NetPriority.h"
#include "objects/NetManager.h"
#include <QObject>
#include <QElapsedTimer>
#include <QThread>
#include <map>
#include <mutex>
#include <vector>
#include "ui/Window.h"

namespace {
    struct Job {
        QFuture<void> future;
        bool selfContained;
    };
    std::mutex jobsMutex;
    std::multimap<const void *, Job> jobs;   // the jobs of each screen (the finished ones are dropped each time the screen is looked at)

    std::string ownerOf(Window * window) {   // (the screen the job works for, read here on the screen's own thread)
        return window ? window->windowTitle().toStdString() : std::string{};
    }
}

FutureVoid::FutureVoid(Window * parent, const function<void()>& downloadFunc, const function<void()>& updateFunc, bool selfContained)
    : updateFunc{updateFunc}
    , watcher{new QFutureWatcher<void>}
    , future{(NetManager::trackOwner(parent), QtConcurrent::run([downloadFunc, parent, owner = ownerOf(parent)] {
          if (!AppState::quitting) {   // queued behind other work when the app starts closing: skip it
              const Activity::Task counted{owner.empty() ? std::string{"a background job"} : owner};
              const NetPriority::Carry owned{0, parent};   // its requests are the screen's: dropped if the screen closes first
              downloadFunc();
          }
      }))}
{
    watcher->setFuture(future);
    {
        const std::lock_guard lock{jobsMutex};
        for (auto it = jobs.begin(); it != jobs.end();) {   // (the ones done: not kept)
            it = it->second.future.isFinished() ? jobs.erase(it) : std::next(it);
        }
        jobs.emplace(static_cast<const void *>(parent), Job{future, selfContained});
    }
    QObject::connect(watcher, &QFutureWatcher<void>::finished, parent, [this] {
        update();
        delete watcher;
        delete this;
    });
}

void FutureVoid::update() {
    updateFunc();
    finished = true;
}

bool FutureVoid::isFinished() const {
    return finished;
}

void FutureVoid::waitForJobsOf(const void * owner, int milliseconds) {
    std::vector<QFuture<void>> waiting;
    {
        const std::lock_guard lock{jobsMutex};
        const auto range = jobs.equal_range(owner);
        for (auto it = range.first; it != range.second; ++it) {
            if (!it->second.selfContained && !it->second.future.isFinished()) {
                waiting.push_back(it->second.future);
            }
        }
    }
    if (waiting.empty()) {
        return;
    }
    NetManager::cancelOwner(owner);   // what the jobs wait for from the network is dropped: they come back at once, empty
    QElapsedTimer timer;
    timer.start();
    for (auto& future : waiting) {
        while (!future.isFinished() && timer.elapsed() < milliseconds) {
            QThread::msleep(5);
        }
    }
}
