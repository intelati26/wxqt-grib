// *****************************************************************************
// * Copyright (c) 2020, 2021, 2022, 2023, 2024 joshua.tee@gmail.com. All rights reserved.
// *
// * Refer to the COPYING file of the official project for license.
// *****************************************************************************

#include "settings/SettingsBox.h"
#include "common/GlobalVariables.h"
#include "gfs/GfsRender.h"
#include "misc/TextViewerStatic.h"
#include "settings/UIPreferences.h"
#include "ui/AppMode.h"
#include "util/Utility.h"
#include "util/UtilityList.h"
#include "util/UtilityTheme.h"
#include "util/HomeThumbnails.h"

namespace {
vector<string> rtmaProductLabels() {
    vector<string> labels;
    for (const auto& value : HomeThumbnails::rtmaValues()) {
        labels.push_back(value.label);
    }
    return labels;
}
}

SettingsBox::SettingsBox(Window * parent)
    : Widget{parent}
    , button{parent, None, "Keyboard Shortcuts"}
    , buttonClearCache{parent, None, "Clear the model data cache"}
    , cacheUsage{parent, ""}
    , homeScreenLabel{parent, "Homescreen widgets: choose and order them under Home Screen Order (drag, tick)."}
    , generalLabel{parent, "General preferences:"}
    , themeLabel{parent, "Theme (light / dark)"}
    , themeComboBox{parent, UtilityTheme::labels}
    , rtmaLabel{parent, "Home screen RTMA picture: product"}
    , rtmaComboBox{parent, rtmaProductLabels()}
    , contactEmailLabel{parent, "Contact email for weather API requests (optional)"}
    , contactEmailEntry{parent}
{
    boxMain.setSpacing(10);
    boxMain.addLayout(boxCenter);
    boxMain.addLayout(boxRight);
    setLayout(boxMain.getView());

    // configs.push_back(std::make_unique<Switch>(parent, "Use new NWS API", "USE_NWS_API_SEVEN_DAY", true));
    // configs.push_back(std::make_unique<Switch>(parent, "Use new NWS API - Hourly", "USE_NWS_API_HOURLY", true));

    configs.push_back(std::make_unique<Switch>(parent, "Simple: fewer entries on the toolbar, in the lists of models and charts and in the More menus (off: Advanced, all of it)", AppMode::preference, false));
    configs.push_back(std::make_unique<Switch>(parent, "Show mini SevereDashboard on main screen", "MAINSCREEN_SEVERE_DASH", false));
    configs.push_back(std::make_unique<Switch>(parent, "Show the hourly graph on the home screen", "HOURLY_GRAPH", true));
    configs.push_back(std::make_unique<Switch>(parent, "Sea level pressure (every 3 hours, from Open-Meteo) on the hourly graph", "HOURLY_GRAPH_PRESSURE", true));
    configs.push_back(std::make_unique<Switch>(parent, "Sky cover and rain amounts (the NWS grid) on the hourly graph", "HOURLY_GRAPH_CLOUD_RAIN", true));
    configs.push_back(std::make_unique<Switch>(parent, "Show the forecast point (the week at a glance and the outlooks, as the NWS forecast points page) on the home screen", "HOME_FORECAST_POINT", true));
    configs.push_back(std::make_unique<Switch>(parent, "Refresh the home screen automatically (every interval below; the toolbar's update button and Ctrl-U toggle it)", "MAIN_SCREEN_AUTO_REFRESH", true));
    configs.push_back(std::make_unique<Switch>(parent, "Captions under the home screen pictures", "HOME_CAPTIONS", true));
    configs.push_back(std::make_unique<Switch>(parent, "Home screen pictures fit the rows (stretched evenly to the width of their area; the size above is the least)", "FIT_THUMBNAILS", true));
    configs.push_back(std::make_unique<Switch>(parent, "A 'Set product...' button under the home screen RTMA picture (off: chosen here only)", "RTMA_SECOND_BUTTON", true));
    configs.push_back(std::make_unique<Switch>(parent, "A click on the main window brings it over the other windows (off: they stay above it)", "MAIN_WINDOW_RAISES", true));
    configs.push_back(std::make_unique<Switch>(parent, "Toggle scroll wheel motion", "NEXRAD_SCROLLWHEEL", false));
    configs.push_back(std::make_unique<Switch>(parent, "Remember last GOES image", "REMEMBER_GOES", false));
    configs.push_back(std::make_unique<Switch>(parent, "Remember last Radar Mosaic image", "REMEMBER_MOSAIC", false));
    configs.push_back(std::make_unique<Switch>(parent, "Tiled Windows", "TILED_WINDOWS", false));
    configs.push_back(std::make_unique<Switch>(parent, "Master Map shown through the GPU (OpenGL: smooth pan and zoom; off: as before; for a map opened after)", "MM_GPU", false));
    configs.push_back(std::make_unique<Switch>(parent, "Model charts in the model guidance site's color bands (where it has them)", "MAG_COLORS", true));
    configs.push_back(std::make_unique<Switch>(parent, "Join the line breaks inside the paragraphs of text products (forecast discussions and the like) so they wrap to the window", "TEXT_REFLOW", true));

    numberPickers.push_back(std::make_unique<NumberPicker>(parent, "Main screen image size", "MAIN_SCREEN_IMAGE_SIZE", 400, 200, 800, 25));
    numberPickers.push_back(std::make_unique<NumberPicker>(parent, "Home screen refresh interval (in minutes)", "MAIN_SCREEN_DATA_REFRESH_INTERVAL", 10, 1, 60, 1));
    numberPickers.push_back(std::make_unique<NumberPicker>(parent, "Toolbar icon size", "TOOLBAR_ICON_SIZE", 36, 10, 72, 4));
    numberPickers.push_back(std::make_unique<NumberPicker>(parent, "Forecast icon size", "NWS_ICON_SIZE_PREF", 62, 10, 120, 4));
    numberPickers.push_back(std::make_unique<NumberPicker>(parent, "Font size", "GENERAL_FONT_SIZE", 13, 6, 30, 1));
    numberPickers.push_back(std::make_unique<NumberPicker>(parent, "Model data kept on disk for this many hours (applied when the program starts)", "MODEL_CACHE_HOURS", 48, 1, 720, 6));
    numberPickers.push_back(std::make_unique<NumberPicker>(parent, "Model data cache size limit (MB; the oldest go first)", "MODEL_CACHE_MB", 2048, 200, 20000, 200));

    button.connect([parent] { new TextViewerStatic{parent, GlobalVariables::mainScreenShortcuts}; });

    homeScreenLabel.setBlue();
    homeScreenLabel.setWordWrap(false);
    boxCenter.addWidget(homeScreenLabel);   // a pointer to where the home screen pictures are chosen

    generalLabel.setBlue();
    boxCenter.addWidget(generalLabel);

    themeLabel.setWordWrap(false);
    themeComboBox.setIndex(UtilityTheme::prefIndex());
    themeComboBox.connect([this] { changeTheme(); });
    themeRow.addWidget(themeComboBox);
    themeRow.addWidget(themeLabel);
    boxCenter.addLayout(themeRow);

    rtmaLabel.setWordWrap(false);
    for (size_t i = 0; i < HomeThumbnails::rtmaValues().size(); i++) {
        if (HomeThumbnails::rtmaValues()[i].chart == HomeThumbnails::rtmaSecondChart()) {
            rtmaComboBox.setIndex(static_cast<int>(i));
        }
    }
    rtmaComboBox.connect([this] { changeRtmaProduct(); });
    rtmaRow.addWidget(rtmaComboBox);
    rtmaRow.addWidget(rtmaLabel);
    boxCenter.addLayout(rtmaRow);

    contactEmailLabel.setWordWrap(true);
    contactEmailEntry.setText(Utility::readPref("CONTACT_EMAIL", ""));
    contactEmailEntry.connect([this] { changeContactEmail(); });
    boxCenter.addWidget(contactEmailLabel);
    boxCenter.addWidget(contactEmailEntry);

    for (auto i : range(configsLeft.size())) {
        boxLeft.addWidget(*configsLeft[i]);
    }
    for (auto i : range(configs.size())) {
        boxCenter.addWidget(*configs[i]);
    }

    boxRight.addWidget(button);
    for (auto i : range(numberPickers.size())) {
        boxRight.addLayout(*numberPickers[i]);
    }
    cacheUsage.setWordWrap(true);
    boxRight.addWidget(cacheUsage);
    boxRight.addWidget(buttonClearCache);
    buttonClearCache.connect([this] {
        GfsRender::clearCache();
        showCacheUsage();
    });
    showCacheUsage();
    boxLeft.addStretch();
    boxCenter.addStretch();
    boxRight.addStretch();
}

void SettingsBox::showCacheUsage() {
    const auto megabytes = static_cast<double>(GfsRender::cacheUsage()) / (1024.0 * 1024.0);
    cacheUsage.setText(string{"The model data cache (the fields of the GFS, RRFS, NBM and the other models drawn from GRIB) holds "} + std::to_string(static_cast<long long>(megabytes + 0.5)) + " MB.");
}

void SettingsBox::changeTheme() {
    auto index = themeComboBox.getIndex();
    if (index < 0 || index >= static_cast<int>(UtilityTheme::values.size())) {
        index = 0;
    }
    const auto value = UtilityTheme::values[index];
    Utility::writePref(UtilityTheme::pref, value);
    UtilityTheme::applyTheme(value);
}

void SettingsBox::changeRtmaProduct() {
    const auto index = static_cast<size_t>(std::max(0, rtmaComboBox.getIndex()));
    if (index < HomeThumbnails::rtmaValues().size()) {
        Utility::writePref("RTMA_SECOND_CHART", HomeThumbnails::rtmaValues()[index].chart);
    }
}

void SettingsBox::changeContactEmail() {
    Utility::writePref("CONTACT_EMAIL", contactEmailEntry.getText());
}
