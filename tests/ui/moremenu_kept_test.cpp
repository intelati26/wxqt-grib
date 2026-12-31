// The "More" menu of a screen (ui/MoreMenu), second part: a check box as a tick, a control put on the row by a tick that is remembered, and a menu with a name of its own on any layout.
#include <cstdio>
#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QHBoxLayout>
#include <QMenu>
#include <QPushButton>
#include <QSettings>
#include <QTemporaryDir>
#include "ui/MoreMenu.h"
#include "util/MyApplication.h"

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); failures++; } } while (0)

static QAction * entry(const MoreMenu& more, const QString& text) {
    for (auto * action : more.menu()->actions()) {
        if (action->text() == text) {
            return action;
        }
    }
    std::printf("no entry %s\n", qPrintable(text));
    std::exit(1);
}

int main(int argc, char ** argv) {
    QApplication app{argc, argv};
    QTemporaryDir folder;
    MyApplication::preferences = new QSettings{folder.filePath("prefs.ini"), QSettings::IniFormat};
    for (int opened = 0; opened < 2; opened++) {   // the window opened, and opened again
        QWidget window;
        auto * row = new QHBoxLayout{&window};
        MoreMenu more{&window, row, "TEST_ALL", "Time"};
        CHECK(more.button()->text().startsWith("Time"));
        auto * check = new QCheckBox{"Deviations", &window};
        auto * date = new QWidget{&window};
        more.add(check, "", [check] { return check->isChecked(); });
        more.addTick(date, "Go to a date", "TEST_DATE");
        window.show();
        QCoreApplication::processEvents();
        CHECK(!check->isVisible());
        CHECK(date->isVisible() == (opened == 1));   // as it was left
        int toggled = 0;
        QObject::connect(check, &QCheckBox::toggled, [&toggled] { toggled++; });
        more.fill();
        CHECK(entry(more, "Deviations")->isCheckable() && !entry(more, "Deviations")->isChecked());
        entry(more, "Deviations")->trigger();
        CHECK(check->isChecked() && toggled == 1 && check->isVisible());
        more.fill();
        CHECK(entry(more, "Deviations")->isChecked());
        entry(more, "Deviations")->trigger();
        CHECK(!check->isChecked() && !check->isVisible());
        CHECK(entry(more, "Go to a date")->isChecked() == (opened == 1));
        if (opened == 0) {
            entry(more, "Go to a date")->trigger();
            CHECK(date->isVisible());
        }
    }
    std::printf(failures == 0 ? "OK\n" : "FAILED: %d\n", failures);
    return failures == 0 ? 0 : 1;
}
