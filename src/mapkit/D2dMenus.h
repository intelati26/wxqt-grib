// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#ifndef D2DMENUS_H
#define D2DMENUS_H

#include <map>
#include <string>
#include <vector>

// The Master Map's layers under the menu headings of the AWIPS D2D screen (Models, Surface, ...), for the row of menus across the top of the map. Only which layer goes where; the menus
// themselves are made by the map.
namespace D2dMenus {
    // the headings in their order across the top
    const std::vector<std::string>& names();
    // the heading of a layer, from its id ("obs/airports") ; "" when no heading takes it
    std::string menuOf(const std::string& layerId);
    // the title it stands under in that menu ("Hail and rotation"); "" when the menu has no titles
    std::string sectionOf(const std::string& layerId);
    // which layers are in one panel only, as text ("radar/mrms=1;obs/airports=2;"), and back; panels are 1 to 4
    std::string panesText(const std::map<std::string, int>& panes);
    std::map<std::string, int> panesFrom(const std::string& text);
    // the panel of `count` where a layer given to panel `pane` is drawn: with two panels the third goes left, the fourth right
    int paneShown(int pane, int count);
}

#endif  // D2DMENUS_H
