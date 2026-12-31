// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#ifndef MOREMENU_H
#define MOREMENU_H

#include <functional>
#include <string>
#include <vector>
#include <QObject>
#include <QString>

class FlowBox;
class QLayout;
class QMenu;
class QPushButton;
class QWidget;

// The controls of a screen that are not used every time, behind one "More" button. Each stays the button or box it was, with everything the screen does to it (its text, its choice, hidden when
// the model has no use for it); the menu is made from them each time it opens: a button is an entry that presses it, a button with a menu and a box of choices are submenus, a check box is a tick.
// A control that is in use (a comparison is on, charts are side by side) stands on the row, so that nothing changes the picture out of sight. "Show every control" puts all of them there.
class MoreMenu : public QObject {
public:
    // `row` is where the controls stand when they are shown; `preference` keeps "Show every control"
    // `name`: what the button says when a window has several of these (the chart's, the time bar's)
    MoreMenu(QWidget * parent, QLayout * row, const std::string& preference, const QString& name = "More");
    MoreMenu(QWidget * parent, FlowBox& row, const std::string& preference);
    QPushButton * button() const { return open; }
    void section(const QString& title);
    // `label` names it in the menu ("": a button's own text). `inUse`: whether it stands on the row now; none: never (but for "Show every control")
    void add(QWidget * control, const QString& label = "", std::function<bool()> inUse = {});
    // a control that is only wanted on the row (a date to type): its entry is a tick that puts it there, kept in `kept` (a preference; "": not kept)
    void addTick(QWidget * control, const QString& label, const std::string& kept = "");
    void everyday(QWidget * control);   // in the menu in Simple too (AppMode); the others are left out there, but for one in use, which stands on the row as ever
    void refresh();   // which controls stand on the row, after something changed (the choices of the boxes are followed)
    void fill();      // makes the menu's entries (done as it opens)
    QMenu * menu() const { return entries; }

protected:
    bool eventFilter(QObject *, QEvent *) override;

private:
    struct Item {
        QString section;             // the title of the section that begins here ("" for a control)
        QWidget * control{nullptr};
        QWidget * holder{nullptr};   // on the row, round the control: shown or not here, the control itself by the screen
        QString label;
        std::function<bool()> inUse;
        bool tick{false};
        std::string kept;
        bool ticked{false};
        bool everyday{false};
    };
    static bool offered(const QWidget * control);   // the screen has not hidden it
    void place(QWidget * control, Item item);
    QWidget * parentWidget;
    QLayout * row;
    std::string preference;
    bool all{false};
    QPushButton * open;
    QMenu * entries;
    std::vector<Item> items;
};

#endif  // MOREMENU_H
