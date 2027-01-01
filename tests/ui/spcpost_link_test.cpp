// SPC Post with an area carried from another model page (PageLink): the run list it is still asking for must not be thrown away with it, or the page stays on "loading run list..." for good.
// No network: the server of the listings is set to a port of this computer where nothing answers.
#include <cstdio>
#include <QApplication>
#include <QElapsedTimer>
#include <QSettings>
#include <QTemporaryDir>
#include "models/PageLink.h"
#include "models/SpcPostViewer.h"
#include "ui/Window.h"
#include "util/MyApplication.h"

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); failures++; } } while (0)

int main(int argc, char ** argv) {
    QApplication app{argc, argv};
    QTemporaryDir folder;
    MyApplication::preferences = new QSettings{folder.filePath("prefs.ini"), QSettings::IniFormat};
    MyApplication::preferences->setValue("SERVER_nomads", "https://127.0.0.1:1");
    Window window{nullptr};
    auto * page = new SpcPostViewer{&window};
    static_cast<LinkedPage *>(page)->takeLink({QDateTime{}, "Southern Plains"});
    CHECK(!static_cast<LinkedPage *>(page)->chosen().valid.isValid());
    QElapsedTimer waited;
    waited.start();
    while (waited.elapsed() < 30000 && !page->windowTitle().endsWith("no data available for this run")) {
        app.processEvents(QEventLoop::AllEvents, 100);
    }
    std::printf("title: %s\n", qPrintable(page->windowTitle()));
    CHECK(page->windowTitle().endsWith("no data available for this run"));   // the empty listing came back and was used
    std::printf(failures ? "%d FAILED\n" : "all ok\n", failures);
    std::fflush(stdout);
    std::_Exit(failures ? 1 : 0);
}
