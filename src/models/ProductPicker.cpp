// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#include "models/ProductPicker.h"
#include "gfs/GfsModels.h"
#include <QRegularExpression>
#include "models/PrecipitationPicker.h"
#include "hurricane/HafsIntensity.h"
#include "ui/UiStandards.h"
#include <algorithm>
#include <map>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QStandardItemModel>
#include <QVBoxLayout>

namespace {
    constexpr int idRole = Qt::UserRole;
    constexpr int tipRole = Qt::UserRole + 1;
    constexpr int foldRole = Qt::UserRole + 2;   // the index of the fold a list item stands for, -1 (or none) for a chart
}

std::vector<std::string> ProductPicker::groupOrder() {
    return {"Upper air", "Surface", "Precipitation and moisture", "Severe: instability", "Severe: rotation and shear", "Severe: storm structure", "Severe: composite indices", "Storms and severe",
            "Boundary layer and fire weather", "Air quality and smoke", "Aviation and visibility", "Tropical and dynamics", "Probability: precipitation", "Probability: severe and storms",
            "Probability: aviation and visibility", "Probability: temperature and wind", "Ensemble: spread, spaghetti and paintballs", "Ensemble: percentiles and extremes", "Ensemble: single members",
            "Changes and trends", "Anomalies", "Satellite",
            "Ocean and waves", "Swaths"};
}

ProductPicker::ProductPicker(QWidget * parent, const std::string& model, const std::vector<Entry>& entries, const std::string& current, const std::vector<std::string>& favorites,
                             const std::vector<GfsChart::OverlayChoice>& extras, const std::vector<std::string>& ticked)
    : QDialog{parent, Qt::Tool}
    , entries{entries}
    , favorites{favorites}
    , extras{extras}
    , current{current}
    , title{model}
{
    setAttribute(Qt::WA_DeleteOnClose);
    setWindowTitle(QString::fromStdString(model) + " charts");
    resize(430, 640);
    auto * column = new QVBoxLayout{this};
    search = new QLineEdit{this};
    search->setPlaceholderText(QString{"Search %1 charts"}.arg(entries.size()));
    search->setClearButtonEnabled(true);
    column->addWidget(search);
    tree = new QTreeWidget{this};
    tree->setHeaderHidden(true);
    tree->setRootIsDecorated(true);
    tree->setUniformRowHeights(true);
    tree->setMinimumHeight(340);
    column->addWidget(tree, 1);
    {   // the charts that differ only by a number: one product in the list, and a dropdown for each number under it
        std::vector<std::string> ids, labels;
        for (const auto& e : this->entries) {
            ids.push_back(e.id);
            labels.push_back(e.label);
        }
        folds = ChartControls::fold(ids, labels);
        for (size_t i = 0; i < folds.size(); i++) {
            foldAt.push_back(folds[i].atOf(folds[i].ids.front()));
            for (const auto& id : folds[i].ids) {
                foldOf[id] = static_cast<int>(i);
            }
            if (const auto at = folds[i].atOf(current); !at.empty()) {
                foldAt[i] = at;
            }
        }
        controls = new QWidget{this};
        auto * panel = new QVBoxLayout{controls};
        panel->setContentsMargins(0, 0, 0, 0);
        controlRow = new QHBoxLayout;
        panel->addLayout(controlRow);
        controlNote = new QLabel{controls};
        controlNote->setWordWrap(true);
        controlNote->setForegroundRole(QPalette::PlaceholderText);
        panel->addWidget(controlNote);
        controls->hide();
        column->addWidget(controls);
    }
    auto * row = new QHBoxLayout;
    star = new QPushButton{this};
    row->addWidget(star);
    row->addStretch();
    choose = UiStandards::button(this, "Show this chart");
    row->addWidget(choose);
    column->addLayout(row);
    if (!extras.empty()) {   // the lines and barbs that go on top of any chart: a section that opens, so the list keeps its room
        bool anyTicked = false;
        auto * toggle = new QPushButton{this};
        toggle->setFlat(true);
        toggle->setStyleSheet("text-align: left; font-weight: bold;");
        column->addWidget(toggle);
        auto * group = new QWidget{this};
        auto * inner = new QGridLayout{group};
        inner->setContentsMargins(8, 0, 0, 0);
        inner->setHorizontalSpacing(8);
        // The wind, temperature, humidity and height as a table: a row for each level and, for each field, a box for the color fill (laid over the chart's own), for lines and (the wind) for barbs.
        // The rest (the sea level pressure, the thicknesses) are listed under it.
        struct Cell {
            int row{-1}, column{-1};
        };
        const std::vector<std::string> tags{"10m", "850", "700", "500", "300", "250", "200"};
        const std::vector<std::string> rowNames{"10 m / 2 m", "850 mb", "700 mb", "500 mb", "300 mb", "250 mb", "200 mb"};
        // the columns: wind fill, lines, barbs; temperature fill, lines; humidity fill, lines; height fill, lines
        const std::vector<std::pair<std::string, std::vector<std::string>>> fields{{"Wind", {"fill", "lines", "barbs"}}, {"Temperature", {"fill", "lines"}}, {"Humidity", {"fill", "lines"}}, {"Height", {"fill", "lines"}}};
        const auto cellOf = [&] (const std::string& id) {
            Cell cell;
            std::string field, style, tag;
            if (id.compare(0, 5, "fill_") == 0 || id.compare(0, 5, "line_") == 0) {
                const auto first = id.find('_', 5);
                if (first == std::string::npos) {
                    return cell;
                }
                style = id.compare(0, 4, "fill") == 0 ? "fill" : "lines";
                field = id.substr(5, first - 5);
                tag = id.substr(first + 1);
            } else if (id.compare(0, 6, "barbs_") == 0) {
                field = "wind";
                style = "barbs";
                tag = id.substr(6);
            } else if (id.size() == 4 && id[0] == 'z') {   // z500: the height lines
                field = "hgt";
                style = "lines";
                tag = id.substr(1);
            } else {
                return cell;
            }
            const std::string fieldName = field == "wind" ? "Wind" : field == "temp" ? "Temperature" : field == "rh" ? "Humidity" : field == "hgt" ? "Height" : "";
            int column = 1;
            for (const auto& [name, styles] : fields) {
                for (const auto& each : styles) {
                    if (name == fieldName && each == style) {
                        cell.column = column;
                    }
                    column++;
                }
            }
            if (tag == "2m") {
                tag = "10m";   // the ground row is one
            }
            const auto at = std::find(tags.begin(), tags.end(), tag);
            if (at != tags.end() && cell.column > 0) {
                cell.row = static_cast<int>(at - tags.begin()) + 2;
            }
            return cell;
        };
        {   // the headings
            int column = 1;
            for (const auto& [name, styles] : fields) {
                auto * title = new QLabel{"<b>" + QString::fromStdString(name) + "</b>", group};
                title->setAlignment(Qt::AlignCenter);
                inner->addWidget(title, 0, column, 1, static_cast<int>(styles.size()));
                for (const auto& style : styles) {
                    auto * small = new QLabel{QString::fromStdString(style), group};
                    small->setAlignment(Qt::AlignCenter);
                    UiStandards::muted(small);
                    inner->addWidget(small, 1, column++);
                }
            }
            for (size_t i = 0; i < rowNames.size(); i++) {
                inner->addWidget(new QLabel{QString::fromStdString(rowNames[i]), group}, static_cast<int>(i) + 2, 0);
            }
        }
        int more = 0;   // the lines that are not of the table, two to a row under it
        int moreRow = static_cast<int>(rowNames.size()) + 3;
        bool moreHeading = false;
        std::vector<size_t> chanceBoxes;   // the SPC's chances: two dropdowns choose among them, the boxes stay out of sight
        for (const auto& extra : extras) {
            const auto cell = cellOf(extra.id);
            auto * box = new QCheckBox{cell.row >= 0 ? QString{} : QString::fromStdString(extra.label), group};
            box->setToolTip(QString::fromStdString(extra.label + (extra.group == "Fill" ? " (a translucent color fill over the chart's own)" : extra.group == "Lines" ? " (lines)" : extra.group.find("barb") != std::string::npos ? " (wind barbs)" : "")));
            const bool on = std::find(ticked.begin(), ticked.end(), extra.id) != ticked.end();
            box->setChecked(on);
            anyTicked = anyTicked || on;
            boxes.push_back(box);
            if (extra.group == "SPC chances") {
                box->hide();
                chanceBoxes.push_back(boxes.size() - 1);
                continue;
            }
            if (cell.row >= 0) {
                inner->addWidget(box, cell.row, cell.column, Qt::AlignCenter);
            } else {
                if (!moreHeading) {
                    inner->addWidget(new QLabel{"<b>Other lines</b>", group}, moreRow++, 0, 1, 10);
                    moreHeading = true;
                }
                inner->addWidget(box, moreRow, (more % 2) * 5, 1, 5);
                if (++more % 2 == 0) {
                    moreRow++;
                }
            }
            QObject::connect(box, &QCheckBox::clicked, [this, box] {   // winds of several levels stack on the chart (each its own color); a fill is one at a time
                for (size_t i = 0; i < boxes.size(); i++) {
                    if (boxes[i] == box && box->isChecked() && this->extras[i].group == "Fill") {
                        for (size_t k = 0; k < boxes.size(); k++) {
                            if (boxes[k] != box && this->extras[k].group == "Fill") {
                                boxes[k]->setChecked(false);
                            }
                        }
                    }
                }
                this->ticked();
            });
        }
        if (!chanceBoxes.empty()) {   // the SPC's chances as lines: what (thunder, tornado, hail, wind, any severe) and for when; the pair picks one of the hidden boxes
            if (more % 2 == 1) {
                moreRow++;
            }
            inner->addWidget(new QLabel{"<b>SPC chance</b> (lines in the SPC's colors, from 1 or 2 per cent)", group}, moreRow++, 0, 1, 10);
            auto * what = new QComboBox{group};
            for (const char * name : {"None", "Thunderstorm", "Tornado", "Hail", "Wind", "Any severe"}) {
                what->addItem(name);
            }
            auto * when = new QComboBox{group};
            for (const char * name : {"4-hour", "Rest of the day", "1-hour", "Days 2-8 (GEFS, North America)", "Days 2-8, significant (GEFS, North America)"}) {
                when->addItem(name);
            }
            auto * note = new QLabel{group};
            UiStandards::muted(note);
            auto * line = new QHBoxLayout;
            line->addWidget(what);
            line->addWidget(when);
            line->addWidget(note, 1);
            inner->addLayout(line, moreRow++, 0, 1, 10);
            // (what, when) -> the chart: the SPC post-processing's own (REFSCT, GREFS) by the hours, the machine-learning ones (GEFS-MLP) by day
            const auto idOf = [] (int field, int window) -> std::string {
                if (field <= 0) {
                    return {};
                }
                static const char * const names[] = {"", "thunder", "tor", "hail", "wind", "severe"};
                const std::string name = names[field];
                if (window == 3 || window == 4) {
                    const std::string kind = window == 3 ? "std" : "sig";
                    return field == 1 ? (window == 3 ? "post:SPCGEFS:thunder_24hr" : std::string{}) : "post:SPCGEFS:gefsmlp_" + name + "_" + kind;
                }
                if (field == 5) {
                    return {};
                }
                if (field == 1) {
                    return std::string{"post:SPCPOST:thunder_"} + (window == 0 ? "4hr" : window == 1 ? "full" : "1hr");
                }
                return window == 2 ? std::string{} : "post:SPCPOST:severe_" + name + (window == 0 ? "_4hr" : "_full");
            };
            std::string now;   // what is ticked now
            for (const auto i : chanceBoxes) {
                if (boxes[i]->isChecked()) {
                    now = extras[i].id;
                }
            }
            for (int f = 0; f < what->count() && !now.empty(); f++) {
                for (int w = 0; w < when->count(); w++) {
                    if (idOf(f, w) == now) {
                        what->setCurrentIndex(f);
                        when->setCurrentIndex(w);
                    }
                }
            }
            const auto apply = [this, what, when, note, chanceBoxes, idOf] {
                const auto id = idOf(what->currentIndex(), when->currentIndex());
                bool found = false;
                for (const auto i : chanceBoxes) {
                    const bool on = !id.empty() && this->extras[i].id == id;
                    boxes[i]->setChecked(on);
                    found = found || on;
                }
                note->setText(what->currentIndex() > 0 && !found ? "no chart for this choice" : QString{});
                this->ticked();
            };
            QObject::connect(what, &QComboBox::activated, group, apply);
            QObject::connect(when, &QComboBox::activated, group, apply);
        }
        column->addWidget(group);
        const auto show = [toggle, group] (bool open) {
            group->setVisible(open);
            toggle->setText(open ? QString::fromUtf8("\u25BE Add fields to the chart: fill, lines, barbs") : QString::fromUtf8("\u25B8 Add fields to the chart: fill, lines, barbs"));
        };
        show(anyTicked);
        QObject::connect(toggle, &QPushButton::clicked, [group, show] { show(!group->isVisible()); });
        // the levels of the lower troposphere together: a chart with the 850 and 700 mb winds and heights stacked on it (850 red, 700 green)
        const auto has = [this] (const std::string& id) { return std::any_of(this->extras.begin(), this->extras.end(), [&id] (const auto& e) { return e.id == id; }); };
        const auto hasChart = [this] (const std::string& id) { return std::any_of(this->entries.begin(), this->entries.end(), [&id] (const Entry& e) { return e.id == id; }); };
        if (has("z850") && has("z700") && has("barbs_850") && has("barbs_700")) {
            const auto preset = [this, column, show] (const std::string& chart, const char * label, const char * tip) {
                auto * levels = UiStandards::button(this, label, tip);
                column->addWidget(levels);
                QObject::connect(levels, &QPushButton::clicked, [this, show, chart] {
                    const std::vector<std::string> want{"z850", "z700", "barbs_850", "barbs_700"};
                    for (size_t i = 0; i < boxes.size(); i++) {
                        boxes[i]->setChecked(std::find(want.begin(), want.end(), this->extras[i].id) != want.end());
                    }
                    show(true);
                    this->ticked();
                    if (this->onPick) {
                        this->current = chart;
                        this->onPick(this->current);
                    }
                });
            };
            if (hasChart("500_wnd_ht")) {
                preset("500_wnd_ht", "850/700/500 wind", "The 500 mb wind and height chart with the 850 and 700 mb winds and heights stacked on it: 850 red, 700 green, 500 black");
            }
            if (hasChart("850_700_rh")) {
                preset("850_700_rh", "850/700 humidity, wind", "The mean relative humidity of 850 and 700 mb with the winds and heights of both levels stacked on it: 850 red, 700 green");
            }
        }
    }
    {   // the precipitation charts as parts (what, period, lines) instead of the list of them
        std::vector<std::string> ids, labels;
        for (const auto& e : this->entries) {
            ids.push_back(e.id);
            labels.push_back(e.label);
        }
        if (PrecipitationPicker::offeredFor(ids)) {
            auto * parts = UiStandards::button(this, "Precip by parts...", "Precipitation by parts");
            parts->setToolTip("Choose the precipitation chart by what it shows (amount over a period, since the start, type, rate, snowfall), the period and the lines, instead of from the list");
            column->addWidget(parts);
            QObject::connect(parts, &QPushButton::clicked, [this, parts, ids, labels] {
                auto * picker = new PrecipitationPicker{this, ids, labels, this->current};
                picker->setAttribute(Qt::WA_DeleteOnClose);
                picker->onPick = [this, picker] (const std::string& id) {
                    this->current = id;
                    if (this->onPick) {
                        this->onPick(id);
                    }
                    picker->close();
                };
                picker->show();
                (void) parts;
            });
        }
    }
    fill();
    QObject::connect(search, &QLineEdit::textChanged, [this] (const QString& text) { filter(text); });
    QObject::connect(search, &QLineEdit::returnPressed, [this] { pickCurrent(); });
    QObject::connect(tree, &QTreeWidget::itemDoubleClicked, [this] (QTreeWidgetItem *, int) { pickCurrent(); });
    QObject::connect(tree, &QTreeWidget::currentItemChanged, [this] (QTreeWidgetItem *, QTreeWidgetItem *) { itemChanged(); updateStar(); });
    QObject::connect(choose, &QPushButton::clicked, [this] { pickCurrent(); });
    QObject::connect(star, &QPushButton::clicked, [this] { toggleFavorite(); });
    itemChanged();   // (the chart the screen is on may be a folded one: its dropdowns show from the start)
    search->setFocus();
}

void ProductPicker::setWording(const QString& plural, const QString& chooseText) {
    setWindowTitle(QString::fromStdString(title) + " " + plural);
    search->setPlaceholderText(QString{"Search %1 %2"}.arg(entries.size()).arg(plural));
    choose->setText(chooseText);
}

void ProductPicker::setNote(const QString& text) {
    auto * note = new QLabel{text, this};
    note->setWordWrap(true);
    note->setForegroundRole(QPalette::PlaceholderText);
    if (auto * column = qobject_cast<QVBoxLayout *>(layout())) {
        column->insertWidget(2, note);   // (below the search box and the list)
    }
}

bool ProductPicker::isEveryday(const QTreeWidgetItem * item) const {
    std::vector<std::string> ids{item->data(0, idRole).toString().toStdString()};
    if (const auto fold = item->data(0, foldRole); fold.isValid()) {
        ids = folds[static_cast<size_t>(fold.toInt())].ids;
    }
    return std::any_of(ids.begin(), ids.end(), [this] (const std::string& id) {
        return id == current || std::find(shortIds.begin(), shortIds.end(), id) != shortIds.end() || std::find(favorites.begin(), favorites.end(), id) != favorites.end();
    });
}

void ProductPicker::setShort(const std::vector<std::string>& ids) {
    const auto has = std::count_if(entries.begin(), entries.end(), [&ids] (const Entry& e) { return std::find(ids.begin(), ids.end(), e.id) != ids.end(); });
    if (has < 3 || has == static_cast<long>(entries.size())) {
        return;
    }
    shortIds = ids;
    whole = new QCheckBox{QString{"Show all %1"}.arg(entries.size()), this};
    whole->setToolTip("The short list is what Simple shows (Settings > General); a search looks through all of them");
    if (auto * column = qobject_cast<QVBoxLayout *>(layout())) {
        column->insertWidget(2, whole);
    }
    QObject::connect(whole, &QCheckBox::toggled, this, [this] {
        fill();
        filter(search->text());
    });
    filter(search->text());
}

void ProductPicker::fill() {
    tree->clear();
    const auto isFavorite = [this] (const std::string& id) { return std::find(favorites.begin(), favorites.end(), id) != favorites.end(); };
    const auto add = [this, &isFavorite] (QTreeWidgetItem * parent, const Entry& e) {
        auto * item = new QTreeWidgetItem{parent, QStringList{(isFavorite(e.id) ? QString::fromUtf8("★ ") : QString{}) + QString::fromStdString(e.label)}};
        item->setData(0, idRole, QString::fromStdString(e.id));
        item->setToolTip(0, QString::fromStdString(e.tip.empty() ? e.id : e.tip));
        item->setData(0, tipRole, QString::fromStdString(e.tip));
        if (e.id == current) {
            QFont bold = item->font(0);
            bold.setBold(true);
            item->setFont(0, bold);
        }
        return item;
    };
    QTreeWidgetItem * currentItem = nullptr;
    const auto addGroup = [this, &add, &currentItem] (const std::string& name, const std::vector<const Entry *>& list, bool open) {
        if (list.empty()) {
            return;
        }
        auto * top = new QTreeWidgetItem{tree, QStringList{QString::fromStdString(name) + QString{"  (%1)"}.arg(list.size())}};
        QFont bold = top->font(0);
        bold.setBold(true);
        top->setFont(0, bold);
        top->setFlags(top->flags() & ~Qt::ItemIsSelectable);
        for (const auto * e : list) {
            auto * item = add(top, *e);
            const auto inFold = foldOf.find(e->id);
            if (inFold != foldOf.end()) {   // the front chart of a fold stands for all of them
                const auto& f = folds[inFold->second];
                item->setText(0, QString::fromStdString(f.title) + QString{"  (%1)"}.arg(f.ids.size()));
                item->setData(0, foldRole, inFold->second);
                QString members;
                for (const auto& id : f.ids) {
                    members += QString::fromStdString(" " + id + " " + labelOf(id));
                }
                item->setData(0, tipRole, members);
                QString choices;
                for (const auto& d : f.dimensions) {
                    choices += (choices.isEmpty() ? "" : ", ") + QString::fromStdString(d.name);
                }
                item->setToolTip(0, "Choose " + choices + " below");
                QFont plain = item->font(0);
                plain.setBold(foldOf.count(current) && foldOf.at(current) == inFold->second);
                item->setFont(0, plain);
            }
            if ((e->id == current || (inFold != foldOf.end() && foldOf.count(current) && foldOf.at(current) == inFold->second)) && currentItem == nullptr) {
                currentItem = item;
            }
        }
        top->setExpanded(open);
    };
    std::vector<const Entry *> stars;
    for (const auto& id : favorites) {
        const auto found = std::find_if(entries.begin(), entries.end(), [&id] (const Entry& e) { return e.id == id; });
        if (found != entries.end()) {
            stars.push_back(&*found);
        }
    }
    addGroup("Favorites", stars, true);
    std::vector<std::string> order = groupOrder();
    for (const auto& e : entries) {
        if (std::find(order.begin(), order.end(), e.group) == order.end()) {
            order.push_back(e.group);
        }
    }
    for (const auto& name : order) {
        std::vector<const Entry *> list;
        for (const auto& e : entries) {
            if (e.group == name) {
                const auto inFold = foldOf.find(e.id);
                if (inFold != foldOf.end() && folds[inFold->second].ids.front() != e.id) {   // (a fold is listed once, by its first chart)
                    continue;
                }
                list.push_back(&e);
            }
        }
        if (name == "Upper air") {   // the levels from the top down (200, 250 ... 925), and in each the fields in one order: wind, temperature, humidity, vorticity, the rest (the list was in the order the charts were made)
            const auto level = [] (const Entry * e) {
                const auto label = QString::fromStdString(e->label);
                const auto digits = label.left(label.indexOf(QRegularExpression{"[^0-9]"}));
                return digits.isEmpty() ? 100000 : digits.toInt();
            };
            const auto field = [] (const Entry * e) {
                const auto label = QString::fromStdString(e->label).toLower();
                return label.contains("wind") ? 0 : label.contains("temperature") ? 1 : label.contains("humidity") ? 2 : label.contains("vorticity") ? 3 : 4;
            };
            std::stable_sort(list.begin(), list.end(), [&] (const Entry * a, const Entry * b) { return std::make_pair(level(a), field(a)) < std::make_pair(level(b), field(b)); });
        }
        if (name == "Precipitation and moisture") {   // the amounts by their period (1, 3, 6 ... hours, then the total), then the charts with lines and the rest as they were made
            const auto rank = [] (const Entry * e) {
                static const QRegularExpression period{"precip_p(\\d+)$"};
                const auto m = period.match(QString::fromStdString(e->id));
                if (m.hasMatch()) {
                    return m.captured(1).toInt();
                }
                return e->id.find("precip_ptot") != std::string::npos ? 1000 : 100000;
            };
            std::stable_sort(list.begin(), list.end(), [&] (const Entry * a, const Entry * b) { return rank(a) < rank(b); });
        }
        bool holdsCurrent = false;
        for (const auto * e : list) {
            const auto inFold = foldOf.find(e->id);
            holdsCurrent = holdsCurrent || e->id == current || (inFold != foldOf.end() && foldOf.count(current) && foldOf.at(current) == inFold->second);
        }
        addGroup(name, list, holdsCurrent);
    }
    if (currentItem) {
        tree->setCurrentItem(currentItem);
        tree->scrollToItem(currentItem);
    }
    updateStar();
}

void ProductPicker::filter(const QString& text) {
    const auto needle = text.trimmed().toLower();
    const bool brief = needle.isEmpty() && !shortIds.empty() && !whole->isChecked();
    for (int g = 0; g < tree->topLevelItemCount(); g++) {
        auto * top = tree->topLevelItem(g);
        int shown = 0;
        for (int i = 0; i < top->childCount(); i++) {
            auto * item = top->child(i);
            const bool match = brief ? isEveryday(item) : needle.isEmpty() || item->text(0).toLower().contains(needle) || item->data(0, idRole).toString().toLower().contains(needle) || item->data(0, tipRole).toString().toLower().contains(needle);
            item->setHidden(!match);
            shown += match ? 1 : 0;
        }
        top->setHidden(shown == 0);
        if (!shortIds.empty()) {   // (the number after a group's name is of what is listed)
            const auto name = top->text(0);
            top->setText(0, name.left(name.lastIndexOf("  (")) + QString{"  (%1)"}.arg(shown));
            if (brief) {
                top->setExpanded(true);
            }
        }
        if (!needle.isEmpty()) {
            top->setExpanded(shown > 0);
        }
    }
    if (!needle.isEmpty()) {   // the first match is the one Enter picks
        for (int g = 0; g < tree->topLevelItemCount(); g++) {
            auto * top = tree->topLevelItem(g);
            for (int i = 0; i < top->childCount(); i++) {
                if (!top->child(i)->isHidden()) {
                    tree->setCurrentItem(top->child(i));
                    return;
                }
            }
        }
    }
}

std::string ProductPicker::selectedId() const {
    const auto * item = tree->currentItem();
    if (!item || !item->parent()) {
        return {};
    }
    const auto fold = item->data(0, foldRole);
    if (fold.isValid() && fold.toInt() >= 0 && fold.toInt() < static_cast<int>(folds.size())) {   // a folded product: the chart its dropdowns make
        return folds[fold.toInt()].idAt(foldAt[fold.toInt()]);
    }
    const auto entry = item->data(0, idRole).toString().toStdString();
    const auto found = variants.find(entry);
    if (found != variants.end()) {   // an entry with variants: the one the dropdown says
        const auto at = variantAt.count(entry) ? variantAt.at(entry) : 0;
        return found->second.at(static_cast<size_t>(std::clamp<int>(at, 0, static_cast<int>(found->second.size()) - 1))).id;
    }
    return entry;
}

std::string ProductPicker::labelOf(const std::string& id) const {
    const auto found = std::find_if(entries.begin(), entries.end(), [&id] (const Entry& e) { return e.id == id; });
    return found == entries.end() ? std::string{} : found->label;
}

// a product that is a fold shows its dropdowns; any other hides them
void ProductPicker::itemChanged() {
    const auto * item = tree->currentItem();
    const auto fold = item && item->parent() ? item->data(0, foldRole) : QVariant{};
    if (fold.isValid() && fold.toInt() >= 0 && fold.toInt() < static_cast<int>(folds.size())) {
        showControls(fold.toInt());
    } else if (item && item->parent() && variants.count(item->data(0, idRole).toString().toStdString())) {
        showVariants(item->data(0, idRole).toString().toStdString());
    } else {
        shownFold = -1;
        controls->hide();
    }
}

void ProductPicker::setVariants(const std::map<std::string, std::vector<Variant>>& byEntry, const std::string& currentId) {
    variants = byEntry;
    for (const auto& [entry, list] : variants) {
        variantAt[entry] = 0;
        for (size_t i = 0; i < list.size(); i++) {
            if (list[i].id == currentId) {
                variantAt[entry] = static_cast<int>(i);
            }
        }
    }
    itemChanged();   // (the list may already be on the entry that has them)
    updateStar();
}

// an entry with variants: one dropdown, the way the model says it ("Detail": the resolutions)
void ProductPicker::showVariants(const std::string& entry) {
    shownFold = -1;
    while (QLayoutItem * old = controlRow->takeAt(0)) {
        delete old->widget();
        delete old;
    }
    combos.clear();
    const auto& list = variants.at(entry);
    settingControls = true;
    auto * box = new QVBoxLayout;
    auto * caption = new QLabel{"Resolution", controls};
    UiStandards::muted(caption);
    box->addWidget(caption);
    auto * combo = new QComboBox{controls};
    for (const auto& v : list) {
        combo->addItem(QString::fromStdString(v.label));
    }
    combo->setCurrentIndex(variantAt[entry]);
    QObject::connect(combo, QOverload<int>::of(&QComboBox::activated), [this, entry] (int index) {
        if (!settingControls) {
            variantAt[entry] = index;
            const auto * chosen = GfsModels::find(selectedId());
            controlNote->setText(chosen ? QString::fromStdString(chosen->label) : QString{});
            updateStar();
        }
    });
    box->addWidget(combo);
    combos.push_back(combo);
    auto * holder = new QWidget{controls};
    holder->setLayout(box);
    controlRow->addWidget(holder);
    controlRow->addStretch();
    settingControls = false;
    const auto * def = GfsModels::find(list.at(static_cast<size_t>(variantAt[entry])).id);
    controlNote->setText(def ? QString::fromStdString(def->label) : QString{});
    controls->show();
}

void ProductPicker::showControls(int fold) {
    shownFold = fold;
    const auto& f = folds[fold];
    while (QLayoutItem * old = controlRow->takeAt(0)) {   // the dropdowns of the product before
        delete old->widget();
        delete old;
    }
    combos.clear();
    settingControls = true;
    for (size_t d = 0; d < f.dimensions.size(); d++) {
        auto * box = new QVBoxLayout;
        auto * caption = new QLabel{QString::fromStdString(f.dimensions[d].name), controls};
        UiStandards::muted(caption);
        box->addWidget(caption);
        auto * combo = new QComboBox{controls};
        for (const auto& v : f.dimensions[d].values) {
            combo->addItem(QString::fromStdString(v));
        }
        combo->setCurrentIndex(foldAt[fold][d]);
        QObject::connect(combo, QOverload<int>::of(&QComboBox::activated), [this, d] (int) { controlChanged(d); });
        box->addWidget(combo);
        combos.push_back(combo);
        auto * holder = new QWidget{controls};
        holder->setLayout(box);
        controlRow->addWidget(holder);
    }
    controlRow->addStretch();
    settingControls = false;
    controls->show();
    refreshControls();
}

// one dropdown was changed: the others stay, unless no chart has that combination, then they move the least that reaches one (and the note says so)
void ProductPicker::controlChanged(size_t dimension) {
    if (settingControls || shownFold < 0) {
        return;
    }
    const auto& f = folds[shownFold];
    auto at = foldAt[shownFold];
    const int value = combos[dimension]->currentIndex();
    at[dimension] = value;
    QString note;
    if (f.idAt(at).empty()) {
        const auto moved = f.nearest(foldAt[shownFold], dimension, value);
        if (!moved.empty()) {
            for (size_t d = 0; d < at.size(); d++) {
                if (d != dimension && moved[d] != at[d]) {
                    note += (note.isEmpty() ? "No chart with that choice; moved " : ", ") + QString::fromStdString(f.dimensions[d].name + " to " + f.dimensions[d].values[moved[d]]);
                }
            }
            at = moved;
        }
    }
    foldAt[shownFold] = at;
    settingControls = true;
    for (size_t d = 0; d < combos.size(); d++) {
        combos[d]->setCurrentIndex(at[d]);
    }
    settingControls = false;
    refreshControls();
    if (!note.isEmpty()) {
        controlNote->setText(note + ".");
    }
}

// the values that no chart has with the other dropdowns as they are are greyed, and the chart the choices make is named
void ProductPicker::refreshControls() {
    if (shownFold < 0) {
        return;
    }
    const auto& f = folds[shownFold];
    const auto& at = foldAt[shownFold];
    for (size_t d = 0; d < combos.size(); d++) {
        if (auto * model = qobject_cast<QStandardItemModel *>(combos[d]->model())) {
            for (int v = 0; v < static_cast<int>(f.dimensions[d].values.size()); v++) {
                if (auto * item = model->item(v)) {
                    bool on = f.allowed(at, d, v);
                    if (on && available) {   // (the chart this value makes, with the other dropdowns as they are, must be drawable at the hour on view)
                        auto made = at;
                        made[d] = v;
                        const auto id = f.idAt(made);
                        on = id.empty() || available(id);
                    }
                    item->setEnabled(on);
                }
            }
        }
    }
    const auto id = f.idAt(at);
    controlNote->setText(id.empty() ? QString{"No chart with this choice."} : QString::fromStdString(labelOf(id)) + (available && !available(id) ? QString{"  (nothing to draw at the hour on view)"} : QString{}));
    updateStar();
}

void ProductPicker::pickCurrent() {
    const auto id = selectedId();
    if (id.empty()) {
        return;
    }
    if (onPick) {
        onPick(id);
    }
    close();
}

void ProductPicker::updateStar() {
    const auto id = selectedId();
    const bool is = std::find(favorites.begin(), favorites.end(), id) != favorites.end();
    star->setEnabled(!id.empty());
    star->setText(is ? QString::fromUtf8("★ Remove from favorites") : QString::fromUtf8("☆ Add to favorites"));
}

void ProductPicker::toggleFavorite() {
    const auto id = selectedId();
    if (id.empty()) {
        return;
    }
    const auto found = std::find(favorites.begin(), favorites.end(), id);
    if (found != favorites.end()) {
        favorites.erase(found);
    } else {
        favorites.push_back(id);
    }
    if (onFavorites) {
        onFavorites(favorites);
    }
    const auto text = search->text();
    fill();
    filter(text);
}

void ProductPicker::ticked() {
    std::vector<std::string> out;
    for (size_t i = 0; i < boxes.size(); i++) {
        if (boxes[i]->isChecked()) {
            out.push_back(extras[i].id);
        }
    }
    if (onOverlays) {
        onOverlays(out);
    }
}

// where an area goes in the picker's tree
std::string ProductPicker::sectorGroup(const std::string& id) {
    static const std::map<std::string, std::string> groups{
        {"CONUS", "United States"}, {"NORTHEAST", "United States"}, {"MID-ATLANTIC", "United States"}, {"SOUTHEAST", "United States"}, {"GREAT-LAKES", "United States"},
        {"OHIO-VALLEY", "United States"}, {"S-PLAINS", "United States"}, {"C-PLAINS", "United States"}, {"N-PLAINS", "United States"}, {"ROCKIES", "United States"}, {"SOUTHWEST", "United States"},
        {"PACIFIC-NW", "United States"}, {"CALIFORNIA", "United States"}, {"GULF-COAST", "United States"}, {"ALASKA", "United States"}, {"HAWAII", "United States"}, {"HAWAII-ISLANDS", "United States"}, {"PUERTO-RICO", "United States"}, {"GUAM", "United States"},
        {"NAMER", "North America and the Caribbean"}, {"CENT-AMER", "North America and the Caribbean"}, {"CARIBBEAN", "North America and the Caribbean"},
        {"GULF-MEXICO", "North America and the Caribbean"},
        {"SAMER", "Continents"}, {"AFRICA", "Continents"}, {"EUROPE", "Continents"}, {"ASIA", "Continents"}, {"INDIA", "Continents"}, {"E-ASIA", "Continents"},
        {"SE-ASIA", "Continents"}, {"MIDDLE-EAST", "Continents"}, {"AUSTRALIA", "Continents"},
        {"WEST-ATL", "Oceans"}, {"ATLANTIC", "Oceans"}, {"NORTH-ATL", "Oceans"}, {"EAST-PAC", "Oceans"}, {"NORTH-PAC", "Oceans"}, {"SOUTH-PAC", "Oceans"},
        {"INDIAN-OCEAN", "Oceans"}, {"US-SAMOA", "Oceans"},
        {"GLOBAL", "World and poles"}, {"TROPICS", "World and poles"}, {"NORTHERN-HEMI", "World and poles"}, {"SOUTHERN-HEMI", "World and poles"}, {"NPOLE", "World and poles"}, {"SPOLE", "World and poles"},
        {"POLAR", "World and poles"}, {"ARTIC", "World and poles"}};
    if (id.compare(0, 6, "LOCAL:") == 0) {
        return "Around a saved location";
    }
    if (Hafs::isStormId(id)) {
        return "Storms in the model";
    }
    if (id == "AREA") {
        return "The model's own area";
    }
    const auto found = groups.find(id);
    return found == groups.end() ? "Other" : found->second;
}

