// Simple and Advanced (ui/AppMode): what Simple leaves out of the More menus and the lists of models and charts, that nothing is out of reach, and that its lists name things that exist.
#include <algorithm>
#include <cstdio>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QMenu>
#include <QMenuBar>
#include <QPushButton>
#include <QSettings>
#include <QTemporaryDir>
#include <QTreeWidget>
#include "gfs/GfsChart.h"
#include "gfs/GfsModels.h"
#include "models/ChartPickers.h"
#include "models/UtilityModelNcepInterface.h"
#include "ui/AppMode.h"
#include "ui/MoreMenu.h"
#include "ui/Toolbar.h"
#include "ui/ToolbarGroups.h"
#include "ui/Window.h"
#include "util/MyApplication.h"
#include "util/Utility.h"

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); failures++; } } while (0)

static QStringList entries(MoreMenu& more) {
    more.fill();
    QStringList out;
    for (auto * action : more.menu()->actions()) {
        if (!action->isSeparator()) {
            out << action->text();
        }
    }
    return out;
}

static int listed(const QTreeWidget * tree) {   // the entries on view
    int n = 0;
    for (int g = 0; g < tree->topLevelItemCount(); g++) {
        for (int i = 0; i < tree->topLevelItem(g)->childCount(); i++) {
            n += tree->topLevelItem(g)->isHidden() || tree->topLevelItem(g)->child(i)->isHidden() ? 0 : 1;
        }
    }
    return n;
}

int main(int argc, char ** argv) {
    QApplication app{argc, argv};
    QTemporaryDir folder;
    MyApplication::preferences = new QSettings{folder.filePath("prefs.ini"), QSettings::IniFormat};

    // the standard is Advanced
    CHECK(!AppMode::simple());
    CHECK(AppMode::offersPage("opc.png"));
    int told = 0;
    AppMode::changed = [&told] { told++; };
    AppMode::set(true);
    CHECK(AppMode::simple() && told == 1);
    CHECK(AppMode::offersPage("ncep.png") && !AppMode::offersPage("opc.png"));
    CHECK(AppMode::offersPage("baseline_settings_black_48dp.png"));   // (the way back is in there too)

    {   // the More menu
        QWidget window;
        auto * row = new QHBoxLayout{&window};
        MoreMenu more{&window, row, "TEST_ALL"};
        auto * views = new QPushButton{"Views", &window};
        auto * build = new QPushButton{"Build", &window};
        auto * compare = new QComboBox{&window};
        compare->addItems({"none", "the run before"});
        more.add(views);
        more.add(build);
        more.add(compare, "Compare", [compare] { return compare->currentIndex() > 0; });
        more.everyday(views);
        window.show();
        CHECK(entries(more) == (QStringList{"Views", "2 more (Advanced)"}));
        compare->setCurrentIndex(1);   // in use: on the row and in the menu, whatever the mode
        CHECK(compare->isVisible());
        CHECK(entries(more) == (QStringList{"Views", "Compare", "1 more (Advanced)"}));
        more.menu()->actions().last()->trigger();
        CHECK(!AppMode::simple() && told == 2);
        CHECK(entries(more) == (QStringList{"Views", "Build", "Compare", "Show every control"}));
    }

    // the lists: every name in them is of something there is
    const auto& models = UtilityModelNcepInterface::models();
    for (const auto& id : AppMode::models()) {
        if (std::find(models.begin(), models.end(), id) == models.end()) {
            std::printf("FAIL no model %s\n", id.c_str());
            failures++;
        }
    }
    for (const auto& id : AppMode::charts()) {
        if (!std::any_of(AppMode::models().begin(), AppMode::models().end(), [&id] (const auto& model) { return GfsChart::product(id, model) != nullptr; })) {
            std::printf("FAIL no chart %s\n", id.c_str());
            failures++;
        }
    }
    for (const auto& model : AppMode::models()) {   // each of the models has enough of them to be a list
        const auto n = std::count_if(AppMode::charts().begin(), AppMode::charts().end(), [&model] (const auto& id) { return GfsChart::product(id, model) != nullptr; });
        if (n < 6) {
            std::printf("FAIL %s has %ld of the charts\n", model.c_str(), static_cast<long>(n));
            failures++;
        }
    }

    {   // the picker of charts
        std::vector<std::string> ids, labels;
        UtilityModelNcepInterface::chartList(*GfsModels::find("GFS"), ids, labels);
        const auto open = [&] (const std::string& current) { return ChartPickers::chartPicker(nullptr, "GFS", ChartPickers::chartEntries("GFS", ids, labels), current, [] (const std::string&) {}); };
        const auto wholeBox = [] (QWidget * picker) -> QCheckBox * {
            for (auto * box : picker->findChildren<QCheckBox *>()) {
                if (box->text().startsWith("Show all")) {
                    return box;
                }
            }
            return nullptr;
        };
        auto * advanced = open("500_wnd_ht");
        const int all = listed(advanced->findChild<QTreeWidget *>());
        CHECK(wholeBox(advanced) == nullptr);
        AppMode::set(true);
        auto * simple = open("shear_850_200");   // a chart that is not in the short list, on view
        auto * tree = simple->findChild<QTreeWidget *>();
        const int few = listed(tree);
        std::printf("GFS: %zu charts, %d entries, %d in Simple\n", ids.size(), all, few);
        CHECK(few >= 6 && few < all / 2);
        CHECK(tree->currentItem() != nullptr && !tree->currentItem()->isHidden());
        CHECK(wholeBox(simple) != nullptr);
        simple->findChild<QLineEdit *>()->setText("humidity");   // a search looks through all of them
        const int found = listed(tree);
        advanced->findChild<QLineEdit *>()->setText("humidity");
        CHECK(found > 0 && found == listed(advanced->findChild<QTreeWidget *>()));
        simple->findChild<QLineEdit *>()->clear();
        CHECK(listed(tree) == few);
        if (auto * box = wholeBox(simple)) {
            box->setChecked(true);
            CHECK(listed(tree) == all);
        }
        // a model with none of them keeps its whole list
        ids = {"a", "b", "c", "d"};
        labels = {"A chart", "B chart", "C chart", "D chart"};
        auto * other = open("a");
        CHECK(wholeBox(other) == nullptr && listed(other->findChild<QTreeWidget *>()) == 4);
    }
    // the home toolbar, in each of its three styles: fewer entries, each of the list there, and the button that brings back the rest (it goes itself when it is pressed)
    AppMode::set(false);
    auto * home = new Window{nullptr};
    auto * toolbar = new Toolbar{home, [] {}};
    const auto pageCount = [home] {   // its buttons, or the entries of its menus
        int n = 0;
        for (auto * menu : home->menuBar()->actions()) {
            n += menu->menu() != nullptr ? static_cast<int>(menu->menu()->actions().size()) : 0;
        }
        for (auto * button : home->findChildren<QPushButton *>()) {
            n += button->isFlat() && !button->toolTip().startsWith("Show all pages") ? 1 : 0;
        }
        return n;
    };
    const auto settle = [] { QCoreApplication::processEvents(); QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete); QCoreApplication::processEvents(); };
    for (const auto& id : AppMode::pages()) {
        const auto& items = toolbar->getRouteItems();
        if (!std::any_of(items.begin(), items.end(), [&id] (const auto& item) { return item.id == id; })) {
            std::printf("FAIL no page %s\n", id.c_str());
            failures++;
        }
    }
    for (const int style : {ToolbarGroups::Icons, ToolbarGroups::IconsText, ToolbarGroups::MenuBar}) {
        ToolbarGroups::setMode(style);
        toolbar->rebuild();
        settle();
        const int all = pageCount();
        AppMode::set(true);
        settle();
        const int few = pageCount();
        std::printf("style %d: %d entries, %d in Simple\n", style, all, few);
        CHECK(few == static_cast<int>(AppMode::pages().size()));
        CHECK(all > few);
        bool pressed = false;
        for (auto * button : home->findChildren<QPushButton *>()) {
            if (button->toolTip().startsWith("Show all pages")) {
                button->show();
                button->click();
                emit button->released();
                pressed = true;
                break;
            }
        }
        for (auto * action : home->menuBar()->actions()) {
            if (!pressed && action->text() == "Show all pages") {
                action->trigger();
                pressed = true;
                break;
            }
        }
        settle();
        CHECK(pressed && !AppMode::simple());
        CHECK(pageCount() == all);
    }
    std::printf(failures == 0 ? "all ok\n" : "%d FAILED\n", failures);
    return failures == 0 ? 0 : 1;
}
