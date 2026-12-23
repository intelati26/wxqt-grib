// NetManager against a server on this computer that fails in the ways a real one does: a connection that closes before the whole answer is in is tried again and never handed over as if it were
// whole, a busy server (503) is asked again, a missing file (404) is not, and the same request asked for twice at once is one download
#include <atomic>
#include <cstdio>
#include <thread>
#include <QCoreApplication>
#include <QSettings>
#include <QTcpServer>
#include <QTcpSocket>
#include <QThread>
#include "util/MyApplication.h"
#include "objects/NetManager.h"

static int failed = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAILED: %s (line %d)\n", #c, __LINE__); failed++; } } while (0)

namespace {
    const QByteArray whole(60000, 'x');
    std::atomic<int> cutOnce{0}, cutAlways{0}, busy{0}, missing{0}, slow{0};

    void answer(QTcpSocket * socket, const QByteArray& path) {
        const auto send = [socket] (const QByteArray& status, const QByteArray& body, qsizetype claimed) {
            socket->write("HTTP/1.1 " + status + "\r\nContent-Length: " + QByteArray::number(claimed) + "\r\nConnection: close\r\n\r\n" + body);
            socket->disconnectFromHost();   // (after what is written has gone)
        };
        if (path == "/cut-once") {
            send("206 Partial Content", cutOnce++ == 0 ? whole.left(20000) : whole, whole.size());
        } else if (path == "/cut-always") {
            cutAlways++;
            send("200 OK", whole.left(20000), whole.size());
        } else if (path == "/busy") {
            busy++ == 0 ? send("503 Busy", "busy", 4) : send("200 OK", whole, whole.size());
        } else if (path == "/slow") {
            slow++;
            QThread::msleep(300);
            send("200 OK", whole, whole.size());
        } else {
            missing++;
            send("404 Not Found", "no", 2);
        }
    }
}

int main(int argc, char ** argv) {
    QCoreApplication app{argc, argv};
    MyApplication::preferences = new QSettings{"/tmp/wxqt_netretry_test_prefs.ini", QSettings::IniFormat};
    std::atomic<int> port{0};
    QThread serverThread;
    QObject inThread;
    inThread.moveToThread(&serverThread);
    QObject::connect(&serverThread, &QThread::started, &inThread, [&] {
        auto * server = new QTcpServer{&inThread};
        QObject::connect(server, &QTcpServer::newConnection, &inThread, [server] {
            while (auto * socket = server->nextPendingConnection()) {
                QObject::connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
                QObject::connect(socket, &QTcpSocket::readyRead, socket, [socket] {
                    const auto request = socket->property("request").toByteArray() + socket->readAll();
                    socket->setProperty("request", request);
                    if (request.contains("\r\n\r\n")) {
                        answer(socket, request.split(' ').value(1));
                    }
                });
            }
        });
        server->listen(QHostAddress::LocalHost);
        port = server->serverPort();
    });
    serverThread.start();
    while (port == 0) {
        QThread::msleep(5);
    }
    const auto base = "http://127.0.0.1:" + std::to_string(port.load());
    std::thread worker{[&] {
        auto got = NetManager::get(base + "/cut-once", "bytes=0-59999");
        CHECK(got.bytes == whole && got.status == 206 && cutOnce == 2);
        got = NetManager::get(base + "/cut-always");
        CHECK(got.bytes.isEmpty() && got.status == 0 && cutAlways == 3);
        got = NetManager::get(base + "/busy");
        CHECK(got.bytes == whole && busy == 2);
        got = NetManager::get(base + "/missing");
        CHECK(got.status == 404 && got.bytes == "no" && missing == 1);
        NetManager::Result one, two;
        std::thread a{[&] { one = NetManager::get(base + "/slow"); }};
        std::thread b{[&] { two = NetManager::get(base + "/slow"); }};
        a.join();
        b.join();
        CHECK(one.bytes == whole && two.bytes == whole && slow == 1);
        QMetaObject::invokeMethod(&app, &QCoreApplication::quit, Qt::QueuedConnection);
    }};
    app.exec();
    worker.join();
    NetManager::shutdown();
    serverThread.quit();
    serverThread.wait();
    std::printf(failed == 0 ? "all network retry tests passed\n" : "%d FAILED\n", failed);
    return failed == 0 ? 0 : 1;
}
