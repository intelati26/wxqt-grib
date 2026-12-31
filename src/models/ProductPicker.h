// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#ifndef PRODUCTPICKER_H
#define PRODUCTPICKER_H

#include <functional>
#include <string>
#include <vector>
#include <QCheckBox>
#include <QDialog>
#include <QHBoxLayout>
#include <map>
#include <QLineEdit>
#include <QPushButton>
#include <QTreeWidget>
#include "gfs/GfsChart.h"
#include "models/ChartControls.h"
#include <QComboBox>
#include <QLabel>
#include <QWidget>

// The chart picker of the models drawn from GRIB: their charts number in the dozens, so they are listed in groups (upper air, surface, precipitation, storms ...) with a search box,
// favorites kept at the top, and the lines and wind barbs that can be ticked onto the chart as well ("this and that"). Choosing a chart (double click, or Enter) calls onPick; ticking an
// extra calls onOverlays at once; starring calls onFavorites.
class ProductPicker : public QDialog {
public:
    struct Entry {
        std::string id;
        std::string label;
        std::string group;
        std::string tip;   // the longer text for the hover (and the search); "" shows the id
    };
    ProductPicker(QWidget * parent, const std::string& model, const std::vector<Entry>& entries, const std::string& current, const std::vector<std::string>& favorites,
                  const std::vector<GfsChart::OverlayChoice>& extras, const std::vector<std::string>& ticked);
    // an entry that is one thing at several settings (a model at several resolutions): its variants, the first the entry's own; the dropdown under the list chooses, onPick gets the variant's id.
    // `current` (the id the screen has) says which one the dropdown starts on
    struct Variant {
        std::string id;
        std::string label;
    };
    void refreshAvailability() { refreshControls(); }   // (after `available` is set: the dropdowns already shown)
    void setVariants(const std::map<std::string, std::vector<Variant>>& byEntry, const std::string& currentId);
    // whether a chart can be drawn at the hour on view (a 24 hour period at hour 6, a 3 hour one past hour 144 of the IFS cannot): the dropdowns of a folded product grey the values that
    // would land on one that cannot, and say why. Unset: every chart can.
    std::function<bool(const std::string&)> available;
    std::function<void(const std::string&)> onPick;
    std::function<void(const std::vector<std::string>&)> onOverlays;
    std::function<void(const std::vector<std::string>&)> onFavorites;
    // for choosing something else from the same kind of list (the areas): the window title, the search box and the button say so
    void setWording(const QString& plural, const QString& chooseText);
    // a line of small print under the list (the charts left out, and why)
    void setNote(const QString& text);
    // Simple (ui/AppMode.h): only these entries, the favorites and the one on view, with a box under the list that brings the rest; a search looks through all of them. A list with next to none
    // of them (a model of its own kind) stays whole
    void setShort(const std::vector<std::string>& ids);
    // the group names in the order they are listed
    static std::vector<std::string> groupOrder();
    // where a sector (area) of the models goes in the tree, and the order of those groups
    static std::string sectorGroup(const std::string& id);

private:
    void fill();
    void filter(const QString& text);
    void pickCurrent();
    void toggleFavorite();
    void ticked();
    void updateStar();
    std::string selectedId() const;
    // the charts that differ only by a number as one product with a dropdown for each number (ChartControls): the panel under the list
    void itemChanged();
    void showControls(int fold);
    void showVariants(const std::string& entry);
    void controlChanged(size_t dimension);
    void refreshControls();
    std::string labelOf(const std::string& id) const;
    std::vector<Entry> entries;
    std::vector<std::string> favorites;
    std::vector<GfsChart::OverlayChoice> extras;
    std::string current;
    std::vector<std::string> shortIds;   // empty: the whole list
    QCheckBox * whole{};
    bool isEveryday(const QTreeWidgetItem * item) const;
    std::string title;
    QLineEdit * search{};
    QTreeWidget * tree{};
    QPushButton * star{};
    QPushButton * choose{};
    std::vector<QCheckBox *> boxes;
    std::vector<ChartControls::Folded> folds;       // the folded groups of the charts offered
    std::map<std::string, int> foldOf;              // a chart id -> its fold
    std::vector<std::vector<int>> foldAt;           // each fold's choice, kept while the picker is open
    int shownFold{-1};
    QWidget * controls{};
    QHBoxLayout * controlRow{};
    QLabel * controlNote{};
    std::vector<QComboBox *> combos;
    bool settingControls{false};
    std::map<std::string, std::vector<Variant>> variants;   // the entries that have a dropdown of variants
    std::map<std::string, int> variantAt;                    // each one's choice, kept while the picker is open
};

#endif  // PRODUCTPICKER_H
