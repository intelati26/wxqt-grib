// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#ifndef APPMODE_H
#define APPMODE_H

#include <functional>
#include <string>
#include <vector>

// Simple or Advanced: how much the program offers. Advanced (the standard) is everything. Simple is the home toolbar, the lists of models and charts and the More menus with what is wanted on
// most days; the rest is one click away (each says how many it leaves out), and nothing a person set or keeps is changed by it. What is in Simple is listed in AppMode.cpp and nowhere else,
// but for the controls of the More menus, which are marked where they are made (MoreMenu::everyday).
namespace AppMode {
    inline const char * const preference = "APP_SIMPLE";   // "true": Simple
    bool simple();
    void set(bool simple);                    // saves it and tells `changed`
    extern std::function<void()> changed;     // the home toolbar, drawn again

    const std::vector<std::string>& pages();    // the entries of the home toolbar (RouteItem::id)
    const std::vector<std::string>& models();   // the models of the pickers
    const std::vector<std::string>& charts();   // the charts, of whichever model has them
    bool offersPage(const std::string& id);     // on the toolbar now
}

#endif  // APPMODE_H
