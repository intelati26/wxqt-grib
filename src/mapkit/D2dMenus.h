// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#ifndef D2DMENUS_H
#define D2DMENUS_H

#include <string>
#include <vector>

// The Master Map's layers under the menu headings of the AWIPS D2D screen (Models, Surface, ...), for the row of menus across the top of the map. Only which layer goes where; the menus
// themselves are made by the map.
namespace D2dMenus {
    // the headings in their order across the top
    const std::vector<std::string>& names();
    // the heading of a layer, from its id ("obs/airports") ; "" when no heading takes it
    std::string menuOf(const std::string& layerId);
}

#endif  // D2DMENUS_H
