// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#ifndef PAGELINK_H
#define PAGELINK_H

#include <string>
#include <vector>
#include <QDateTime>

// The time and the area looked at, handed from one page of model charts to the next (another Source of the model screen, or "Other models" of the master map). It is kept in
// memory only: a page that opens on it does not save it as the person's own choice of area or hour (ObjectModel::carriedSector, timeCarried).
// A page that does not have the area, or no hour near the time, keeps its own.
struct PageLink {
    QDateTime valid;      // UTC; not valid: no time to hand on
    std::string sector;   // an area's id or its name on the page it comes from; "" none

    // this link with what the person chose on a page (the parts that page has nothing to say about stay)
    PageLink with(const PageLink& chosen) const;
    // where that area is in a page's list (its ids, and the names shown for them when they are other words), -1 when the page does not have it. The pages call one area by
    // different names: "S-PLAINS", "Southern Plains", "US-SC"
    static int areaIn(const std::string& wanted, const std::vector<std::string>& ids, const std::vector<std::string>& names = {});
    // the hour of a run that is the valid time, else the nearest within an hour and a half (a 3 hourly model beside an hourly one), else -1. `seconds`: the run's hours, in seconds
    static int timeIn(const QDateTime& wanted, const QDateTime& runStart, const std::vector<int>& seconds);
};

// a page that hands on its time and area
class LinkedPage {
public:
    virtual ~LinkedPage() = default;
    virtual PageLink chosen() const = 0;                // what the person chose on this page: not what it was given, nor a standard it opened on
    virtual void takeLink(const PageLink& link) = 0;    // show that time and area, as far as the page has them
};

#endif  // PAGELINK_H
