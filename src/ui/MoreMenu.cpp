// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#include "ui/MoreMenu.h"
#include <utility>
#include <QAction>
#include <QActionGroup>
#include <QComboBox>
#include <QEvent>
#include <QHBoxLayout>
#include <QMenu>
#include <QPushButton>
#include "ui/FlowBox.h"
#include "ui/UiStandards.h"
#include "util/Utility.h"

namespace {
    QString entryText(QString text) {   // a button's words as a menu entry's: no arrow, and "&" is a letter
        text.remove(QString::fromUtf8("\xE2\x96\xBE"));
        return text.trimmed().replace("&", "&&");
    }
}

MoreMenu::MoreMenu(QWidget * parent, FlowBox& row, const std::string& preference)
    : QObject{parent}
    , parentWidget{parent}
    , row{row}
    , preference{preference}
    , all{Utility::readPref(preference, "false") == "true"}
    , open{UiStandards::button(parent, "More  \xE2\x96\xBE", "The controls that are not used every time. One that is in use (a comparison, charts side by side) stands on a row of its own under this one")}
    , entries{new QMenu{open}}
{
    entries->setToolTipsVisible(true);
    open->setMenu(entries);
    QObject::connect(entries, &QMenu::aboutToShow, this, [this] { fill(); });
}

void MoreMenu::section(const QString& title) {
    Item item;
    item.section = title;
    items.push_back(std::move(item));
}

void MoreMenu::place(QWidget * control, Item item) {
    item.control = control;
    item.holder = new QWidget{parentWidget};
    auto * layout = new QHBoxLayout{item.holder};
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(control);
    row.addWidgetReal(item.holder);
    control->installEventFilter(this);
    if (auto * box = qobject_cast<QComboBox *>(control)) {
        QObject::connect(box, &QComboBox::currentIndexChanged, this, [this] { refresh(); });
    }
    items.push_back(std::move(item));
    refresh();
}

void MoreMenu::add(QWidget * control, const QString& label, std::function<bool()> inUse) {
    Item item;
    item.label = label;
    item.inUse = std::move(inUse);
    place(control, std::move(item));
}

void MoreMenu::addTick(QWidget * control, const QString& label) {
    Item item;
    item.label = label;
    item.tick = true;
    place(control, std::move(item));
}

// (a widget that was never shown counts as hidden for Qt: only one that was hidden on purpose is meant)
bool MoreMenu::offered(const QWidget * control) {
    return !(control->isHidden() && control->testAttribute(Qt::WA_WState_ExplicitShowHide));
}

void MoreMenu::refresh() {
    for (const auto& item : items) {
        if (item.control != nullptr) {
            item.holder->setVisible(offered(item.control) && (all || (item.tick ? item.ticked : item.inUse && item.inUse())));
        }
    }
}

bool MoreMenu::eventFilter(QObject * object, QEvent * event) {
    if (event->type() == QEvent::ShowToParent || event->type() == QEvent::HideToParent) {   // the screen shows or hides the control: its place on the row follows
        refresh();
    }
    return QObject::eventFilter(object, event);
}

void MoreMenu::fill() {
    entries->clear();   // (the menus of the buttons are theirs: only their entries here go)
    for (auto * old : entries->findChildren<QMenu *>(QString{}, Qt::FindDirectChildrenOnly)) {
        old->deleteLater();
    }
    QString heading;
    for (size_t i = 0; i < items.size(); i++) {
        const auto& item = items[i];
        if (item.control == nullptr) {
            heading = item.section;
            continue;
        }
        if (!offered(item.control)) {
            continue;
        }
        if (!heading.isEmpty()) {   // (a section with nothing in it has no title)
            entries->addSection(heading);
            heading.clear();
        }
        QAction * action = nullptr;
        if (item.tick) {
            action = entries->addAction(entryText(item.label));
            action->setCheckable(true);
            action->setChecked(item.ticked);
            QObject::connect(action, &QAction::triggered, this, [this, i] (bool on) {
                items[i].ticked = on;
                refresh();
            });
        } else if (auto * box = qobject_cast<QComboBox *>(item.control)) {
            auto * choices = new QMenu{entryText(item.label), entries};
            auto * group = new QActionGroup{choices};
            for (int k = 0; k < box->count(); k++) {
                auto * choice = choices->addAction(entryText(box->itemText(k)));
                choice->setCheckable(true);
                choice->setChecked(k == box->currentIndex());
                group->addAction(choice);
                QObject::connect(choice, &QAction::triggered, box, [box, k] {
                    box->setCurrentIndex(k);
                    emit box->activated(k);   // as a choice in the box itself says
                });
            }
            action = entries->addMenu(choices);
        } else if (auto * press = qobject_cast<QPushButton *>(item.control)) {
            const auto text = entryText(item.label.isEmpty() ? press->text() : item.label);
            if (press->menu() != nullptr) {
                press->menu()->setTitle(text);
                action = entries->addMenu(press->menu());
            } else {
                action = entries->addAction(text);
                QObject::connect(action, &QAction::triggered, press, [press] { press->click(); });
            }
        }
        if (action != nullptr) {
            action->setEnabled(item.control->isEnabledTo(item.holder));
            action->setToolTip(item.control->toolTip());
        }
    }
    entries->addSeparator();
    auto * every = entries->addAction("Show every control");
    every->setToolTip("All of these on rows above the chart, as before there was this menu");
    every->setCheckable(true);
    every->setChecked(all);
    QObject::connect(every, &QAction::triggered, this, [this] (bool on) {
        all = on;
        Utility::writePref(preference, on ? "true" : "false");
        refresh();
    });
}
