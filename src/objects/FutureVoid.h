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
    FutureVoid(Window *, const function<void()>&, const function<void()>&);
    bool isFinished() const;

private:
    void update();
    function<void()> updateFunc;
    QFutureWatcher<void> * watcher;
    QFuture<void> future;
    bool finished;
};

#endif  // FUTUREVOID_H
