// *****************************************************************************
// * Copyright (c) 2020, 2021, 2022, 2023, 2024 joshua.tee@gmail.com. All rights reserved.
// *
// * Refer to the COPYING file of the official project for license.
// *****************************************************************************

#ifndef FUTUREVOID_H
#define FUTUREVOID_H

#include <functional>
#include <QCoreApplication>
#include <QFutureWatcher>
#include <QMetaObject>
#include <QPointer>
#include "ui/Window.h"

using std::function;

// From a background thread: run `f` on the interface thread, if `who` is still there by then. The call goes to the application and `who` is looked at over there, on its own thread, so a screen that was
// closed and deleted while the thread worked is never touched (QMetaObject::invokeMethod(this, ...) from the thread reads the screen first: the crash of 9 Dec 2026).
template <class T, class F>
void postToGui(const QPointer<T>& who, F f) {
    QMetaObject::invokeMethod(QCoreApplication::instance(), [who, f] {
        if (who) {
            f();
        }
    }, Qt::QueuedConnection);
}

class FutureVoid {
public:
    // `selfContained`: the background function works on copies only (it never reads or writes the screen's fields), so a screen that closes does not have to wait for it
    FutureVoid(Window *, const function<void()>&, const function<void()>&, bool selfContained = false);
    bool isFinished() const;
    // A screen that closes: its network requests are dropped and the jobs it started (those that are not selfContained) are waited for, up to `milliseconds`, before its fields go. A job works on the
    // screen's own fields (html = ..., a getX() that fills them): a screen deleted under it is memory written after it was freed.
    static void waitForJobsOf(const void * owner, int milliseconds);

private:
    void update();
    function<void()> updateFunc;
    QFutureWatcher<void> * watcher;
    QFuture<void> future;
    bool finished;
};

#endif  // FUTUREVOID_H
