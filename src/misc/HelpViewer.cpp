// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#include "misc/HelpViewer.h"
#include <QPushButton>
#include <map>
#include <QDesktopServices>
#include <QFile>
#include <QHeaderView>
#include <QSplitter>
#include <QStandardPaths>
#include <QTextBrowser>
#include <QTreeWidget>
#include <QUrl>
#include "gfs/GfsChart.h"
#include "gfs/GfsModels.h"

namespace {
    QString html(const std::string& text) {
        return QString::fromStdString(text).toHtmlEscaped();
    }

    QString modelPage(const GfsModels::Def& d) {
        QString out = "<h2>" + html(d.id) + "</h2><p><i>" + html(d.label) + "</i></p>";
        out += "<h3>Why it matters</h3><p>" + (d.why.empty() ? QString{"<i>No description yet. A model file can carry one with a <code>why</code> line.</i>"} : html(d.why)) + "</p>";
        int charts = 0;
        for (const auto& p : GfsChart::products()) {
            charts += p.source == d.id ? 1 : 0;
        }
        QString hours;
        for (const auto& h : d.hours) {
            hours += (hours.isEmpty() ? "" : ", ") + QString::number(h.from) + "-" + QString::number(h.to) + " h every " + QString::number(h.step);
        }
        out += "<h3>In this app</h3><ul>";
        out += "<li>" + QString::number(charts) + (charts == 1 ? " chart" : " charts") + " in the Model Viewer (its model picker group: " + html(GfsModels::pickerGroup(d.id)) + ")</li>";
        out += "<li>Forecast hours: " + hours + "</li>";
        out += "<li>Runs: " + (d.hourlyRuns ? QString{"every hour"} : QString{"every "} + QString::number(d.cycleStep) + " hours") + "</li>";
        if (d.clone.enabled) {
            out += "<li>Drawn with the same charts as the GFS wherever it has the fields</li>";
        }
        out += "</ul>";
        QString source, read;
        for (const auto& l : d.links) {
            const auto link = "<li><a href=\"" + QString::fromStdString(l.url).toHtmlEscaped() + "\">" + html(l.label) + "</a></li>";
            (l.kind == "source" ? source : read) += link;
        }
        if (!source.isEmpty()) {
            out += "<h3>Where the data is read from</h3><ul>" + source + "</ul>";
        }
        if (!read.isEmpty()) {
            out += "<h3>Further reading</h3><ul>";
            for (const auto& l : d.links) {
                if (l.kind == "source") {
                    continue;
                }
                const auto what = l.kind == "wikipedia" ? "Wikipedia" : l.kind == "background" ? "Background (Wikipedia)" : "From the people who run it";
                out += "<li><a href=\"" + QString::fromStdString(l.url).toHtmlEscaped() + "\">" + html(l.label) + "</a> <span style=\"color:gray\">- " + what + "</span></li>";
            }
            out += "</ul>";
        }
        return out;
    }

    // A model with a Markdown page in the resources (help/models/<id>.md): that text, then what the program knows of the model (the charts, the hours, the runs), kept out of the text so it
    // is never out of date. Empty when the model has no page, and its page is made as before.
    QString markdownPage(const GfsModels::Def& d) {
        QFile file{":/help/models/" + QString::fromStdString(d.id) + ".md"};
        if (!file.open(QIODevice::ReadOnly)) {
            return {};
        }
        QString out = QString::fromUtf8(file.readAll());
        int charts = 0;
        for (const auto& p : GfsChart::products()) {
            charts += p.source == d.id ? 1 : 0;
        }
        QString hours;
        for (const auto& h : d.hours) {
            hours += (hours.isEmpty() ? "" : ", ") + QString::number(h.from) + "-" + QString::number(h.to) + " h every " + QString::number(h.step);
        }
        out += "\n\n## In this app\n\n";
        out += "- " + QString::number(charts) + (charts == 1 ? " chart" : " charts") + " in the Model Viewer (picker group: " + QString::fromStdString(GfsModels::pickerGroup(d.id)) + ")\n";
        out += "- Forecast hours: " + hours + "\n";
        out += "- Runs: " + (d.hourlyRuns ? QString{"every hour"} : QString{"every "} + QString::number(d.cycleStep) + " hours") + "\n";
        if (!d.overriddenBy.empty()) {
            out += "- **Read with your file `" + QString::fromStdString(d.overriddenBy) + "`**: it changes some of this model's lines (an override: see Help > Model files, \"Changing a built-in model\")\n";
        }
        return out;
    }

    QString addModelPage() {
        const auto folder = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/models";
        QString out = "<h2>Adding a model</h2>"
            "<p>A model is a text file. Put a <code>name.model</code> file in</p><p><code>" + folder.toHtmlEscaped() + "</code></p>"
            "<p>and restart the program: it appears in the Model Viewer's model picker and in Settings &gt; Model Sources, where its server is checked.</p>"
            "<p>A file says where the model's files are (<code>url</code>, with <code>{date}</code>, <code>{cycle}</code>, <code>{hour3}</code> and so on), what kind of file it is "
            "(<code>kind = grib</code> with an index, <code>whole</code> for one field per file, <code>netcdf</code>), when runs appear, the forecast hours, and which of the GFS charts it can draw "
            "(<code>clone = true</code> with the variables and levels it has). Add <code>why</code> and <code>link</code> lines and it gets a page here like the others. (The pages of the models that come with the program are Markdown files, <code>help/models/&lt;id&gt;.md</code> in the source.)</p>"
            "<pre>id = MYMODEL\nlabel = My regional model, 3 km\nkind = grib\nurl = https://example.org/{date}/{cycle}/m.t{cycle}z.f{hour3}.grib2\n"
            "cycle_hours = 6\nlag_hours = 4\nhours = 0-48/1\nclone = true\nclone_variables = HGT, TMP, UGRD, VGRD, PRMSL\n"
            "why = What it adds and when to trust it.\nlink = source | The data's page | https://example.org/data</pre>"
            "<p>The full list of keys is in <i>Editing the program's data &gt; Model files</i> here (and <code>docs/model-files.md</code> in the source). A <code>url</code> can begin with a server by name "
            "(<code>{@rrfs-ops}/...</code>), so that a server that moves is changed in one place: see <i>Servers</i>. A map of your own is a chart file, not a model.</p>";
        const auto problems = GfsModels::userProblems();
        if (!problems.empty()) {
            out += "<h3>Files that were not used</h3><ul>";
            for (const auto& p : problems) {
                out += "<li>" + html(p) + "</li>";
            }
            out += "</ul>";
        }
        return out;
    }

    QString sourcesPage() {
        return "<h2>Model sources</h2><p>Models and analyses change: files move, products are retired and replaced. Settings &gt; Model Sources asks each model's server for its newest run "
               "and whether that run lists the fields of the model's first chart, when you open the tab. Nothing is downloaded and nothing runs in the background.</p>"
               "<p>Each check is remembered, so a model has a <b>State</b> and a <b>Last OK</b> time: <b>OK</b> (the newest run is as recent as that model's runs should be), <b>Late</b> (found, but behind: a delay or a skipped cycle), "
               "<b>Moved</b> (the first place of its server did not answer and a fallback did: the fallback is used until the program restarts), <b>Changed</b> (the catalogue check found fields the charts ask for that were in the files and are gone), <b>Failing</b> (the last check failed: it may be your connection), <b>Down</b> (two checks or more failed, ten minutes or more apart) and <b>Retired</b> (down for over a week: the files moved or the product was retired). "
               "A state shows when the tab opens, from the checks made before.</p>"
               "<p>A <b>PROBLEM</b> there means the server did not answer, or the files are no longer where the program looks. The model's page here has the people who run it, "
               "which is where a notice of a change is usually found.</p>"
               "<p>The <b>Servers</b> table above the models lists the places the models read from, by name, and which list each came from (the program's, the project's, yours): a server that has moved is "
               "fixed there by typing the new address, or in a <code>servers.json</code> of your own, without waiting for a new version of the program. <i>Editing the program's data</i> in this Help has the rules.</p>"
               "<p>To see whether a model's files still have what its charts ask for, run <code>WXQT_OPEN=catalogcheck:&lt;model&gt;:&lt;out.json&gt;</code> (see <i>The rules</i>): it lists fields that are gone, "
               "never found, or in the files but not charted.</p>";
    }
}

HelpViewer::HelpViewer(QWidget * parent, const std::string& topic)
    : Window{parent}
{
    setTitle("Help and further reading");
    auto * split = new QSplitter{Qt::Horizontal, this};
    tree = new QTreeWidget{split};
    tree->setHeaderHidden(true);
    page = new QTextBrowser{split};
    page->setOpenLinks(false);   // a link to another guide (server-file.md) opens that page here; a web address opens in the browser
    QObject::connect(page, &QTextBrowser::anchorClicked, this, [this] (const QUrl& url) {
        const auto text = url.toString();
        if (url.scheme() == "http" || url.scheme() == "https") {
            QDesktopServices::openUrl(url);
        } else if (text.endsWith(".md") && QFile::exists(":/help/guides/" + text.section('/', -1))) {
            showTopic("guide:" + text.section('/', -1).chopped(3).toStdString());
        }
    });
    split->addWidget(tree);
    split->addWidget(page);
    split->setStretchFactor(1, 1);
    split->setSizes({260, 700});
    auto * models = new QTreeWidgetItem{tree, {"Models"}};
    std::map<std::string, QTreeWidgetItem *> groups;
    for (const auto& d : GfsModels::all()) {
        const auto group = GfsModels::pickerGroup(d.id);
        auto & node = groups[group];
        if (node == nullptr) {
            node = new QTreeWidgetItem{models, {QString::fromStdString(group)}};
        }
        auto * item = new QTreeWidgetItem{node, {QString::fromStdString(d.id)}};
        item->setData(0, Qt::UserRole, QString::fromStdString("model:" + d.id));
        item->setToolTip(0, QString::fromStdString(d.label));
    }
    auto * editing = new QTreeWidgetItem{tree, {"Editing the program's data"}};   // the files a person can change without a new version of the program: one page for the rules they share, one for each kind
    for (const auto& [title, id] : std::vector<std::pair<const char *, const char *>>{{"The rules, and which file for which job", "guide:editing-rules"}, {"Servers (servers.json)", "guide:server-file"},
                                                                                     {"Chart files (your own maps)", "guide:chart-files"}, {"Ensembles and variables (ensembles.json)", "guide:ensemble-file"}, {"Model files (.model)", "guide:model-files"}}) {
        auto * item = new QTreeWidgetItem{editing, {title}};
        item->setData(0, Qt::UserRole, id);
    }
    tree->expandItem(editing);
    auto * customizing = new QTreeWidgetItem{tree, {"Settings and customizing"}};   // the other things a person can change, one page each (docs/help-*.md)
    for (const auto& [title, id] : std::vector<std::pair<const char *, const char *>>{{"Colors (map colors and chart color scales)", "guide:help-colors"}, {"Checks, presets, favorites, saved views", "guide:help-presets-views"},
                                                                                     {"Home screen order and the toolbar", "guide:help-home-toolbar"}, {"Saved locations", "guide:help-locations"},
                                                                                     {"Local model runs", "guide:help-local-runs"}, {"GDAL and NetCDF files", "guide:help-gdal"}, {"Accounts and keys", "guide:help-accounts"}, {"Coming from AWIPS (menus, keys, names)", "guide:help-awips"}}) {
        auto * item = new QTreeWidgetItem{customizing, {title}};
        item->setData(0, Qt::UserRole, id);
    }
    tree->expandItem(customizing);
    auto * background = new QTreeWidgetItem{tree, {"What things mean"}};   // background pages, one each (docs/help-*.md)
    auto * resolution = new QTreeWidgetItem{background, {"What is model resolution?"}};
    resolution->setData(0, Qt::UserRole, "guide:help-resolution");
    auto * cropsInDrought = new QTreeWidgetItem{background, {"Crops in drought (the drought window)"}};
    cropsInDrought->setData(0, Qt::UserRole, "guide:help-drought-crops");
    auto * otherTools = new QTreeWidgetItem{background, {"Other tools (StormNet, non-free)"}};
    otherTools->setData(0, Qt::UserRole, "guide:help-other-tools");
    tree->expandItem(background);
    auto * howTo = new QTreeWidgetItem{tree, {"Adding a model"}};
    howTo->setData(0, Qt::UserRole, "add");
    auto * check = new QTreeWidgetItem{tree, {"Model sources"}};
    check->setData(0, Qt::UserRole, "sources");
    tree->expandItem(models);
    QObject::connect(tree, &QTreeWidget::currentItemChanged, this, [this] (QTreeWidgetItem * item) {
        if (item != nullptr) {
            showTopic(item->data(0, Qt::UserRole).toString().toStdString());
        }
    });
    box.addWidgetReal(split, 1, Qt::Alignment{});
    box.getAndShow(this);
    setSize(1000, 640);
    page->setHtml("<h2>Help and further reading</h2><p>Pick a model on the left to see why it matters, what the app shows of it and where its data and its documentation are. "
                  "<i>Adding a model</i> says how to add one of your own, and <i>Editing the program's data</i> says how to change a server, a model's layout or a map yourself, without waiting for a new version of the program.</p>");
    if (!topic.empty()) {
        showTopic(topic);
    }
}

void HelpViewer::showTopic(const std::string& topic) {
    if (topic.compare(0, 6, "model:") == 0) {
        if (const auto * d = GfsModels::find(topic.substr(6))) {
            if (const auto markdown = markdownPage(*d); !markdown.isEmpty()) {
                page->setMarkdown(markdown);
                return;
            }
            page->setHtml(modelPage(*d));
            return;
        }
    } else if (topic.compare(0, 6, "guide:") == 0) {   // a page of the guides (docs/*.md, bundled): shown as it is written
        QFile file{QString::fromStdString(":/help/guides/" + topic.substr(6) + ".md")};
        if (file.open(QIODevice::ReadOnly)) {
            page->setMarkdown(QString::fromUtf8(file.readAll()));
        } else {
            page->setHtml("<p>This page is not in this build.</p>");
        }
        return;
    } else if (topic == "add") {
        page->setHtml(addModelPage());
        return;
    } else if (topic == "sources") {
        page->setHtml(sourcesPage());
        return;
    }
}

QPushButton * HelpViewer::button(QWidget * parent, const std::string& topic, const QString& tip) {
    auto * b = new QPushButton{"Help...", parent};
    b->setToolTip(tip.isEmpty() ? QString{"The page about this in the Help window"} : tip);
    QObject::connect(b, &QPushButton::clicked, b, [b, topic] { new HelpViewer{b->window(), topic}; });
    return b;
}
