// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#include "outages/OutageDashboard.h"
#include <map>
#include <set>
#include <QDesktopServices>
#include <QFile>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLocale>
#include <QPushButton>
#include <QTextStream>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>
#include "mapkit/MasterMapViewer.h"
#include "objects/FutureVoid.h"
#include "outages/UtilityCounties.h"
#include "ui/UiStandards.h"

namespace {
    QString count(long n) {
        return QLocale{QLocale::English}.toString(static_cast<qlonglong>(n));
    }

    // a cell that sorts by its number, shown with thousands separators
    QTableWidgetItem * numberItem(long n, const QString& shown = {}) {
        auto * item = new QTableWidgetItem;
        item->setData(Qt::DisplayRole, shown.isEmpty() ? QVariant{static_cast<qlonglong>(n)} : QVariant{shown});
        item->setData(Qt::UserRole, static_cast<qlonglong>(n));
        item->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
        return item;
    }

    // numbers sort as numbers even when shown as text ("12 min", "1,204")
    class SortItem : public QTableWidgetItem {
    public:
        using QTableWidgetItem::QTableWidgetItem;
        bool operator<(const QTableWidgetItem& other) const override {
            const auto a = data(Qt::UserRole), b = other.data(Qt::UserRole);
            if (a.isValid() && b.isValid()) {
                return a.toLongLong() < b.toLongLong();
            }
            return QTableWidgetItem::operator<(other);
        }
    };

    QTableWidgetItem * sorted(long n, const QString& shown) {
        auto * item = new SortItem{shown};
        item->setData(Qt::UserRole, static_cast<qlonglong>(n));
        item->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
        return item;
    }

    QTableWidget * makeTable(QWidget * parent, const QStringList& headers) {
        auto * table = new QTableWidget{0, static_cast<int>(headers.size()), parent};
        table->setHorizontalHeaderLabels(headers);
        table->setEditTriggers(QAbstractItemView::NoEditTriggers);
        table->setSelectionBehavior(QAbstractItemView::SelectRows);
        table->verticalHeader()->hide();
        table->horizontalHeader()->setStretchLastSection(true);
        table->setSortingEnabled(true);
        return table;
    }

    void begin(QTableWidget * table, int rows) {
        table->setSortingEnabled(false);   // (filled unsorted, then sorted once)
        table->clearContents();
        table->setRowCount(rows);
    }

    void end(QTableWidget * table, int column, Qt::SortOrder order) {
        table->setSortingEnabled(true);
        if (table->horizontalHeader()->sortIndicatorSection() < 0 || table->property("sortedOnce").isNull()) {
            table->sortItems(column, order);
            table->setProperty("sortedOnce", true);
        } else {
            table->sortItems(table->horizontalHeader()->sortIndicatorSection(), table->horizontalHeader()->sortIndicatorOrder());
        }
        table->resizeColumnsToContents();
    }
}

OutageDashboard::OutageDashboard(Window * parent) : Window{parent} {
    setAttribute(Qt::WA_DeleteOnClose);
    setTitle("Power outages reported to ODIN");
    auto * body = new QWidget{this};
    auto * column = new QVBoxLayout{body};
    auto * top = new QHBoxLayout;
    statePick = new QComboBox{body};
    statePick->addItem("All states", "");
    statePick->setToolTip("Only this state's counties and the utilities out in it");
    top->addWidget(statePick);
    filter = new QLineEdit{body};
    filter->setPlaceholderText("Filter by county or utility name");
    filter->setClearButtonEnabled(true);
    top->addWidget(filter, 1);
    auto * reload = UiStandards::button(body, "Read again");
    top->addWidget(reload);
    auto * save = UiStandards::button(body, "Save the table as CSV...");
    top->addWidget(save);
    auto * site = UiStandards::button(body, "About ODIN");
    site->setToolTip(OdinOutages::feedPage);
    top->addWidget(site);
    column->addLayout(top);
    totals = new QLabel{body};
    QFont big = totals->font();
    big.setPointSizeF(big.pointSizeF() * 1.35);
    big.setBold(true);
    totals->setFont(big);
    column->addWidget(totals);
    auto * coverNote = new QLabel{"Only the utilities that report to ODIN (the Department of Energy's Outage Data Initiative Nationwide, Oak Ridge National Laboratory) are counted: "
                                 "about 170 at a time, most of them cooperatives and city utilities; many large companies do not report. A place with no outages here may still "
                                 "have them - the Utilities tab shows who reports and when they last did.", body};
    coverNote->setWordWrap(true);
    coverNote->setStyleSheet("color: #b06000;");
    column->addWidget(coverNote);
    status = new QLabel{"Reading ODIN's outage feed...", body};
    column->addWidget(status);
    tabs = new QTabWidget{body};
    counties = makeTable(tabs, {"County", "State", "Customers out", "Utilities out there"});
    states = makeTable(tabs, {"State", "Customers out", "Counties", "Utilities with outages"});
    utilities = makeTable(tabs, {"Utility", "Customers out", "Counties", "Last report", "Minutes ago", "Reports by", "Vendor", "Problem"});
    coverage = makeTable(tabs, {"County", "State", "Coverage", "Utilities serving it", "Reporting to ODIN", "Not reporting"});
    coverage->setToolTip("Whether the outages of each county can be seen here: the utilities serving it (EIA-861, 2024) against those reporting to ODIN");
    counties->setToolTip("Double-click a county to open the Master Map there with the outages on");
    tabs->addTab(counties, "Counties");
    tabs->addTab(states, "States");
    tabs->addTab(utilities, "Utilities (who reports)");
    tabs->addTab(coverage, "Coverage (can it be seen?)");
    column->addWidget(tabs, 1);
    setCentralWidget(body);
    setSize(1100, 760);
    QObject::connect(reload, &QPushButton::clicked, this, [this] { load(); });
    QObject::connect(save, &QPushButton::clicked, this, [this] { saveCsv(); });
    QObject::connect(site, &QPushButton::clicked, this, [] { QDesktopServices::openUrl(QUrl{OdinOutages::feedPage}); });
    QObject::connect(statePick, &QComboBox::currentIndexChanged, this, [this] { fill(); });
    QObject::connect(filter, &QLineEdit::textChanged, this, [this] { fill(); });
    for (auto * table : {counties, coverage}) {
    QObject::connect(table, &QTableWidget::cellDoubleClicked, this, [this, table] (int row, int) {
        const auto * item = table->item(row, 0);
        if (item == nullptr || shapes == nullptr) {
            return;
        }
        const auto found = shapes->byFips.find(item->data(Qt::UserRole + 1).toString().toStdString());
        if (found == shapes->byFips.end()) {
            return;
        }
        const auto& a = found->second;
        auto * map = new MasterMapViewer{this};
        map->openAt(QDateTime::currentDateTimeUtc(), (a.south + a.north) / 2.0, (a.west + a.east) / 2.0, 120.0, {"power/odin", "severe/warnings"}, true);
    });
    }
    QWidget::show();
    load();
    auto * again = new QTimer{this};   // ODIN updates every 5 to 15 minutes
    again->setInterval(10 * 60 * 1000);
    QObject::connect(again, &QTimer::timeout, this, [this] { load(); });
    again->start();
}

void OutageDashboard::load() {
    const int mine = ++generation;
    status->setText("Reading ODIN's outage feed...");
    auto got = std::make_shared<std::shared_ptr<const OdinOutages::Snapshot>>();
    auto names = std::make_shared<std::shared_ptr<const CountyShapes::Set>>();
    new FutureVoid{this,
        [got, names] {
            *got = OdinOutages::fetch();
            *names = CountyShapes::get();
        },
        [this, got, names, mine] {
            if (closed || mine != generation) {
                return;
            }
            shapes = *names;
            if (!(*got)->ok) {
                status->setText(QString::fromStdString((*got)->error) + (snapshot != nullptr ? " - the tables are from " + snapshot->read.toLocalTime().toString("h:mm AP") : QString{}));
                return;
            }
            snapshot = *got;
            // the states in the feed, for the picker (the one chosen kept)
            const auto chosen = statePick->currentData().toString();
            std::set<std::string> present;
            for (const auto& c : snapshot->counties) {
                present.insert(OdinOutages::stateOf(c.fips));
            }
            statePick->blockSignals(true);
            statePick->clear();
            statePick->addItem("All states", "");
            for (const auto& s : present) {
                if (!s.empty()) {
                    statePick->addItem(QString::fromStdString(s), QString::fromStdString(s));
                }
            }
            statePick->setCurrentIndex(std::max(0, statePick->findData(chosen)));
            statePick->blockSignals(false);
            status->setText("Read " + snapshot->read.toLocalTime().toString("h:mm AP") + " (again every 10 minutes while this is open). " +
                            (shapes != nullptr && !shapes->error.empty() ? QString::fromStdString(" County names: " + shapes->error) : QString{}));
            fill();
        }};
}

void OutageDashboard::fill() {
    if (snapshot == nullptr) {
        return;
    }
    const auto state = statePick->currentData().toString().toStdString();
    const auto text = filter->text().trimmed();
    const auto matches = [&text] (const QString& s) { return text.isEmpty() || s.contains(text, Qt::CaseInsensitive); };
    // the counties
    std::vector<const OdinOutages::County *> rows;
    long out = 0;
    std::set<std::string> utilitiesOut;
    for (const auto& c : snapshot->counties) {
        if (!state.empty() && OdinOutages::stateOf(c.fips) != state) {
            continue;
        }
        QString who;
        for (const auto& u : c.utilities) {
            who += (who.isEmpty() ? "" : ", ") + QString::fromStdString(u.name);
        }
        if (!matches(QString::fromStdString(CountyShapes::nameOf(shapes.get(), c.fips))) && !matches(who)) {
            continue;
        }
        rows.push_back(&c);
        out += c.customers;
        for (const auto& u : c.utilities) {
            utilitiesOut.insert(u.eiaId.empty() ? u.name : u.eiaId);
        }
    }
    begin(counties, static_cast<int>(rows.size()));
    for (int i = 0; i < static_cast<int>(rows.size()); i++) {
        const auto& c = *rows[static_cast<size_t>(i)];
        auto name = QString::fromStdString(CountyShapes::nameOf(shapes.get(), c.fips));
        name = name.left(name.lastIndexOf(", ") > 0 ? name.lastIndexOf(", ") : name.size());
        auto * first = new QTableWidgetItem{name};
        first->setData(Qt::UserRole + 1, QString::fromStdString(c.fips));
        counties->setItem(i, 0, first);
        counties->setItem(i, 1, new QTableWidgetItem{QString::fromStdString(OdinOutages::stateOf(c.fips))});
        counties->setItem(i, 2, sorted(c.customers, count(c.customers)));
        QString who;
        for (const auto& u : c.utilities) {
            who += (who.isEmpty() ? "" : ";  ") + QString::fromStdString(u.name) + " " + count(u.customers);
        }
        counties->setItem(i, 3, new QTableWidgetItem{who});
    }
    end(counties, 2, Qt::DescendingOrder);
    // the states
    struct StateRow {
        long customers{0};
        int counties{0};
        std::set<std::string> utilities;
    };
    std::map<std::string, StateRow> byState;
    for (const auto * c : rows) {
        auto& s = byState[OdinOutages::stateOf(c->fips)];
        s.customers += c->customers;
        s.counties++;
        for (const auto& u : c->utilities) {
            s.utilities.insert(u.name);
        }
    }
    begin(states, static_cast<int>(byState.size()));
    int i = 0;
    for (const auto& [name, s] : byState) {
        states->setItem(i, 0, new QTableWidgetItem{QString::fromStdString(name.empty() ? "?" : name)});
        states->setItem(i, 1, sorted(s.customers, count(s.customers)));
        states->setItem(i, 2, numberItem(s.counties));
        states->setItem(i, 3, numberItem(static_cast<long>(s.utilities.size())));
        i++;
    }
    end(states, 1, Qt::DescendingOrder);
    // the utilities: all of ODIN's list (a state chosen: those out in it)
    std::vector<const OdinOutages::Utility *> list;
    for (const auto& u : snapshot->utilities) {
        if (!state.empty() && utilitiesOut.count(u.eiaId.empty() ? u.name : u.eiaId) == 0) {
            continue;
        }
        if (!matches(QString::fromStdString(u.name))) {
            continue;
        }
        list.push_back(&u);
    }
    begin(utilities, static_cast<int>(list.size()));
    for (int r = 0; r < static_cast<int>(list.size()); r++) {
        const auto& u = *list[static_cast<size_t>(r)];
        const long minutes = u.received.isValid() ? u.received.secsTo(snapshot->read) / 60 : 999999;
        utilities->setItem(r, 0, new QTableWidgetItem{QString::fromStdString(u.name)});
        utilities->setItem(r, 1, sorted(u.customers, count(u.customers)));
        utilities->setItem(r, 2, numberItem(u.counties));
        utilities->setItem(r, 3, sorted(u.received.isValid() ? u.received.toSecsSinceEpoch() : 0, u.received.isValid() ? u.received.toLocalTime().toString("ddd h:mm AP") : QString{"never"}));
        utilities->setItem(r, 4, sorted(minutes, !u.received.isValid() ? QString{"-"} : minutes < 120 ? QString::number(minutes) : minutes < 2880 ? QString::number(minutes / 60) + " h" : QString::number(minutes / 1440) + " days"));
        utilities->setItem(r, 5, new QTableWidgetItem{QString::fromStdString(u.resolution).toLower()});
        utilities->setItem(r, 6, new QTableWidgetItem{QString::fromStdString(u.vendor)});
        utilities->setItem(r, 7, new QTableWidgetItem{u.error ? QString{"its last report had an error"} : minutes > 60 ? QString{"quiet over an hour"} : QString{}});
    }
    end(utilities, 1, Qt::DescendingOrder);
    // the coverage: every county, by whether the utilities serving it report
    {
        const auto& table = UtilityCounties::get();
        const auto reportingIds = snapshot->reportingIds(180);
        struct Row { std::string fips; UtilityCounties::Coverage c; };
        std::vector<Row> all;
        for (const auto& [fips, ids] : table.utilitiesIn) {
            if (!state.empty() && OdinOutages::stateOf(fips) != state) {
                continue;
            }
            auto c = UtilityCounties::coverageOf(table, fips, reportingIds);
            const auto join = [&table] (const std::vector<std::string>& v) {
                QStringList l;
                for (const auto& id : v) { l << QString::fromStdString(UtilityCounties::nameOf(table, id)); }
                return l.join("; ");
            };
            const auto county = QString::fromStdString(CountyShapes::nameOf(shapes.get(), fips));
            if (!matches(county) && !matches(join(c.reporting)) && !matches(join(c.silent))) {
                continue;
            }
            all.push_back({fips, std::move(c)});
        }
        begin(coverage, static_cast<int>(all.size()));
        for (int r = 0; r < static_cast<int>(all.size()); r++) {
            const auto& row = all[static_cast<size_t>(r)];
            const int serving = static_cast<int>(row.c.reporting.size() + row.c.silent.size());
            auto name = QString::fromStdString(CountyShapes::nameOf(shapes.get(), row.fips));
            if (name.isEmpty()) {
                name = QString::fromStdString(row.fips);
            }
            name = name.left(name.lastIndexOf(", ") > 0 ? name.lastIndexOf(", ") : name.size());
            auto * first = new QTableWidgetItem{name};
            first->setData(Qt::UserRole + 1, QString::fromStdString(row.fips));
            coverage->setItem(r, 0, first);
            coverage->setItem(r, 1, new QTableWidgetItem{QString::fromStdString(OdinOutages::stateOf(row.fips))});
            const int level = static_cast<int>(row.c.level);   // None 1, Some 2, All 3
            coverage->setItem(r, 2, sorted(level, level == 3 ? "all report" : level == 2 ? QString::number(row.c.reporting.size()) + " of " + QString::number(serving) + " report" : "none report"));
            coverage->setItem(r, 3, numberItem(serving));
            const auto join = [&table] (const std::vector<std::string>& v) {
                QStringList l;
                for (const auto& id : v) { l << QString::fromStdString(UtilityCounties::nameOf(table, id)); }
                return l.join("; ");
            };
            coverage->setItem(r, 4, new QTableWidgetItem{join(row.c.reporting)});
            coverage->setItem(r, 5, new QTableWidgetItem{join(row.c.silent)});
        }
        end(coverage, 2, Qt::AscendingOrder);
    }
    const int reporting = snapshot->reportingWithin(60);
    totals->setText(count(out) + " customers out   in " + count(static_cast<long>(rows.size())) + " counties" + (state.empty() ? QString{} : QString::fromStdString(" of " + state)) +
                    "      " + QString::number(reporting) + " of " + QString::number(snapshot->utilities.size()) + " utilities reported in the last hour");
}

void OutageDashboard::saveCsv() {
    auto * table = qobject_cast<QTableWidget *>(tabs->currentWidget());
    if (table == nullptr) {
        return;
    }
    const auto path = QFileDialog::getSaveFileName(this, "Save the table", "outages_" + tabs->tabText(tabs->currentIndex()).section(' ', 0, 0).toLower() + ".csv", "CSV (*.csv)");
    if (path.isEmpty()) {
        return;
    }
    QFile file{path};
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        status->setText("Could not write " + path);
        return;
    }
    QTextStream out{&file};
    const auto quote = [] (QString s) { return s.contains(',') || s.contains('"') ? "\"" + s.replace("\"", "\"\"") + "\"" : s; };
    QStringList head;
    for (int c = 0; c < table->columnCount(); c++) {
        head << quote(table->horizontalHeaderItem(c)->text());
    }
    out << head.join(',') << "\n";
    for (int r = 0; r < table->rowCount(); r++) {
        QStringList cells;
        for (int c = 0; c < table->columnCount(); c++) {
            const auto * item = table->item(r, c);
            const auto number = item != nullptr ? item->data(Qt::UserRole) : QVariant{};
            const bool plain = number.isValid() && QString{item->text()}.remove(',') == number.toString();   // (a count: written without its separators)
            cells << (item == nullptr ? QString{} : plain ? number.toString() : quote(item->text()));
        }
        out << cells.join(',') << "\n";
    }
    status->setText("Saved " + path + " (" + QString::number(table->rowCount()) + " rows, sources: ODIN, odin.ornl.gov)");
}
