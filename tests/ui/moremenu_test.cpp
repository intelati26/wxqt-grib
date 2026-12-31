// The "More" menu of a screen (ui/MoreMenu): what it lists, what stands on the row, and that an entry does what the control itself does.
#include <cstdio>
#include <QAction>
#include <QApplication>
#include <QComboBox>
#include <QLayout>
#include <QMenu>
#include <QPushButton>
#include <QSettings>
#include <QTemporaryDir>
#include "ui/FlowBox.h"
#include "ui/MoreMenu.h"
#include "util/MyApplication.h"
#include "util/Utility.h"

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); failures++; } } while (0)

int main(int argc, char ** argv) {
    QApplication app{argc, argv};
    QTemporaryDir folder;
    MyApplication::preferences = new QSettings{folder.filePath("prefs.ini"), QSettings::IniFormat};
    QWidget window;
    FlowBox row;
    window.setLayout(row.getView());
    MoreMenu more{&window, row, "TEST_ALL_CONTROLS"};
    auto * press = new QPushButton{&window};
    press->setText(QString::fromUtf8("Colors  \xE2\x96\xBE"));
    auto * box = new QComboBox{&window};
    box->addItems({"Plain", "Change A & B", "Change C"});
    auto * gone = new QPushButton{"Not for this model", &window};
    auto * withMenu = new QPushButton{"Views", &window};
    auto * views = new QMenu{withMenu};
    auto * view = views->addAction("One");
    withMenu->setMenu(views);
    auto * date = new QWidget{&window};
    date->setMinimumSize(50, 20);
    more.section("Empty");
    more.add(gone);
    more.section("The chart");
    more.add(press);
    more.add(box, "Compare", [box] { return box->currentIndex() > 0; });
    more.add(withMenu);
    more.addTick(date, "Go to a date");
    gone->setVisible(false);
    window.show();
    QCoreApplication::processEvents();
    const auto entry = [&more] (const QString& text) -> QAction * {
        for (auto * action : more.menu()->actions()) {
            if (action->text() == text) {
                return action;
            }
        }
        return nullptr;
    };
    more.fill();
    // what the screen has hidden is not listed, nor is a section with nothing in it; the arrow of a button is not part of the entry
    CHECK(entry("Not for this model") == nullptr && entry("Empty") == nullptr && entry("The chart") != nullptr);
    CHECK(entry("Colors") != nullptr && entry("Compare") != nullptr && entry("Views") != nullptr && entry("Go to a date") != nullptr);
    if (failures > 0) {
        return 1;
    }
    // nothing is in use: nothing stands on the row
    CHECK(!press->isVisible() && !box->isVisible() && !withMenu->isVisible() && !date->isVisible());
    // an entry presses the button
    int clicks = 0, released = 0;
    QObject::connect(press, &QPushButton::clicked, [&clicks] { clicks++; });
    QObject::connect(press, &QPushButton::released, [&released] { released++; });
    entry("Colors")->trigger();
    CHECK(clicks == 1 && released == 1);
    // a box is a submenu of its choices, the one it has ticked; picking one is picking it in the box (once), and the box then stands on the row
    int changed = 0, activated = 0;
    QObject::connect(box, &QComboBox::currentIndexChanged, [&changed] { changed++; });
    QObject::connect(box, &QComboBox::activated, [&activated] { activated++; });
    const auto choices = entry("Compare")->menu()->actions();
    CHECK(choices.size() == 3 && choices[0]->isChecked() && !choices[1]->isChecked() && choices[1]->text() == "Change A && B");
    choices[1]->trigger();
    CHECK(box->currentIndex() == 1 && changed == 1 && activated == 1 && box->isVisible() && !press->isVisible());
    box->setCurrentIndex(0);   // put back in the box: off the row
    CHECK(!box->isVisible());
    // a button's own menu is its submenu, and is still there after the menu is made again
    CHECK(entry("Views")->menu() == views);
    more.fill();
    CHECK(entry("Views")->menu() == views && withMenu->menu() == views && views->actions().contains(view));
    // the date is put on the row by its tick, and taken off by it
    entry("Go to a date")->trigger();
    CHECK(date->isVisible());
    more.fill();
    CHECK(entry("Go to a date")->isChecked());
    entry("Go to a date")->trigger();
    CHECK(!date->isVisible());
    // the screen offers a control later, and takes it away
    gone->setVisible(true);
    more.fill();
    CHECK(entry("Not for this model") != nullptr);
    gone->setVisible(false);
    // every control on the row, and the choice kept; still not the one the screen has hidden
    more.fill();
    entry("Show every control")->trigger();
    CHECK(press->isVisible() && box->isVisible() && withMenu->isVisible() && date->isVisible() && !gone->isVisible());
    CHECK(Utility::readPref("TEST_ALL_CONTROLS", "") == "true");
    gone->setVisible(true);
    CHECK(gone->isVisible());
    more.fill();
    entry("Show every control")->trigger();
    CHECK(!press->isVisible() && !gone->isVisible());
    std::printf(failures == 0 ? "OK\n" : "FAILED: %d\n", failures);
    return failures == 0 ? 0 : 1;
}
