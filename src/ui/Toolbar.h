// *****************************************************************************
// * Copyright (c) 2020, 2021, 2022, 2023, 2024 joshua.tee@gmail.com. All rights reserved.
// *
// * Refer to the COPYING file of the official project for license.
// *****************************************************************************

#ifndef TOOLBAR_H
#define TOOLBAR_H

#include <functional>
#include <vector>
#include "objects/AutoUpdate.h"
#include "ui/ButtonToggle.h"
#include "ui/ButtonFlat.h"
#include "ui/ComboBox.h"
#include "ui/RouteItem.h"
#include "ui/VBox.h"
#include "ui/Window.h"

using std::function;
using std::vector;

class ModelScreen;

class Toolbar : public VBox {
public:
    Toolbar(Window *, const function<void()>&);
    void launchSettings();
    void launchHourly();
    void launchWfoText();
    void launchSpcSwoSummary();
    void launchGoesViewer();
    void launchSpcSwoDay1(int);
    void launchNationalText();
    void launchSpcTstormOutlooks();
    void launchSpcCompmap();
    void launchSevereDashboard();
    void launchNhc();
    void launchRadarMosaicViewer();
    void launchLightning();
    void launchObservationSites();
    void launchDssPacket();
    void launchObservations();
    void launchSpcMeso(const string& = "");
    ModelScreen * launchModelViewer();
    void launchModelViewerGeneric(const string&);
    void launchNationalImages();
    void launchUsAlerts();
    void launchRainfallOutlookSummary();
    void launchSpcFireWeatherOutlookSummary();
    void launchSpcStormReports(const string&);
    void launchOpc();
    void launchRtma();
    void refresh();
    void launchRoute(const string& id);   // runs the entry with this RouteItem::id
    void rebuild();   // redraw after the style or the groups changed (Settings > Toolbar Order)
    const vector<RouteItem>& getRouteItems() const;
    void moveRouteItem(int fromIndex, int toIndex);

private:
    void applySavedOrder();
    void persistOrder();
    void rebuildButtons();
    void addDropdownButton(const string& groupName, const vector<string>& ids);
    Window * parent;
    function<void()> reloadFn;
    bool drawnSimple{false};   // as the buttons are now (ui/AppMode.h)
    const string orderPrefToken{"TOOLBAR_ORDER"};
    vector<RouteItem> routeItems;
    vector<ButtonFlat> buttons;

public:
    AutoUpdate autoUpdate;
    ButtonToggle refreshNow;   // one reload of the home screen, now
};

#endif  // TOOLBAR_H
