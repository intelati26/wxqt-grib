// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#ifndef OFFLINEMAPDOWNLOAD_H
#define OFFLINEMAPDOWNLOAD_H

#include <functional>
#include <memory>
#include <QDate>
#include <QNetworkAccessManager>
#include <QProcess>
#include <QString>
#include <QStringList>

// Gets the offline map into a folder: go-pmtiles (a fixed version, its SHA-256 checked before it is run) cuts the area out of the newest Protomaps daily
// build, the label letters are fetched from protomaps/basemaps-assets at a fixed commit, the result is verified and only then takes the place of the file
// that was there. Everything is made in <folder>/.download, removed at the end whatever happened. Built only with MapLibre.
class OfflineMapDownload {
public:
    // `report` is told what is going on; `done` once, with an empty string when the map is in place, else why it is not (cancel() gives no `done`)
    OfflineMapDownload(const QString& folder, const QString& bbox, int maxZoom, std::function<void(const QString&)> report, std::function<void(const QString&)> done);
    ~OfflineMapDownload();
    std::function<void()> beforeInstall;                           // let go of the files that are about to be replaced
    void start();
    void cancel();
    static qint64 spaceNeeded() { return 1500LL * 1000 * 1000; }   // the map (about 850 MB) and room to spare
    static bool possible(QString * why = nullptr);                 // is there a tool for this computer

private:
    void getTool();
    void findBuild(const QDate& day, int left);
    void getLetters(int at);
    bool fillLetters() const;
    void extract();
    void verify();
    void install();
    void get(const QString& url, const QString& what, std::function<void(const QByteArray&)> then);
    void run(const QString& program, const QStringList& arguments, const QString& what, std::function<void()> then);
    void finish(const QString& problem);
    QString work() const { return folder + "/.download"; }
    QString tool() const;

    const QString folder, bbox;
    const int maxZoom;
    std::function<void(const QString&)> report, done;
    QString build;                          // the daily build's address
    std::unique_ptr<QNetworkAccessManager> network;
    std::unique_ptr<QProcess> process;
    bool over{false};
};

#endif  // OFFLINEMAPDOWNLOAD_H
