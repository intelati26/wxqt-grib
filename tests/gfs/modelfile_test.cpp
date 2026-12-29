// The models described by definition files (src/gfs/GfsModelFile.*) must be the models the program had before they were: this prints what each ported model's source and registry entry
// do (urls, file names, hours, clone rules) and compares it with a golden text made from the code they were written in.
//   modelfile_test --write golden.txt    makes the golden;   modelfile_test golden.txt    compares
#include <QSettings>
#include "util/MyApplication.h"
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>
#include "gfs/GfsData.h"
#include "gfs/GfsModelFile.h"
#include "gfs/GfsModels.h"

static std::string describe(const std::string& id) {
    std::ostringstream out;
    const auto * def = GfsModels::find(id);
    if (def == nullptr) {
        return "== " + id + "\nMISSING\n";
    }
    const auto source = def->source("");
    out << "== " << id << "\n";
    out << "label=" << def->label << " source.id=" << source.id << " source.label=" << source.label << "\n";
    out << "sectors=" << static_cast<int>(def->sectors) << " hourlyRuns=" << def->hourlyRuns << " cycleStep=" << def->cycleStep << " overlays=" << def->overlays << " recipeList=" << def->recipeList
        << " onMissing=" << static_cast<int>(def->onMissing) << " preloadHours=" << def->preloadHours << " storm=" << def->storm << "\n";
    if (!def->ensemble.names.empty() || !def->ensemble.pool.empty()) {   // an ensemble's members (written only for one, so the other models' lines stay as they were)
        out << "members=";
        for (size_t i = 0; i < def->ensemble.names.size(); i++) {
            out << def->ensemble.names[i] << (def->ensemble.keys.empty() ? "" : ":" + def->ensemble.keys[i]) << ",";
        }
        out << " label=" << def->ensemble.label << " choices=" << def->ensemble.choices << " pool=";
        for (const auto& [model, letter] : def->ensemble.pool) {
            out << model << " " << letter << ",";
        }
        out << " chances=";
        for (const auto& c : def->ensemble.chances) {
            out << c << ",";
        }
        out << " forecast=" << def->ensemble.forecast << " precip=" << def->ensemble.precip << "\n";
    }
    out << "hours=";
    for (const auto& h : def->hours) {
        out << h.from << "-" << h.to << "/" << h.step << ",";
    }
    out << "\n";
    if (def->runLength) {
        out << "runLength=";
        for (int c = 0; c < 24; c++) {
            out << def->runLength(c) << ",";
        }
        out << "\n";
    }
    const auto& c = def->clone;
    out << "clone enabled=" << c.enabled << " specificHumidity=" << c.specificHumidity << " pieces=" << c.pieces << " prefix=" << c.labelPrefix << "\nids=";
    for (const auto& s : c.ids) out << s << ",";
    out << "\nvariables=";
    for (const auto& s : c.variables) out << s << ",";
    out << "\nlevels=";
    for (const auto& s : c.levels) out << s << ",";
    out << "\nfields=";
    for (const auto& s : c.fields) out << s << ",";
    out << "\nskip=";
    for (const auto& s : c.skip) out << s << ",";
    out << "\nplain=";
    for (const auto& s : c.plain) out << s << ",";
    out << "\nrename=";
    for (const auto& [a, b] : c.rename) out << a << ">" << b << ",";
    out << "\n";
    out << "source cycleHours=" << source.cycleHours << " lagHours=" << source.lagHours << " probeHour=" << source.probeHour << " probeFile=" << source.probeFile << " cyclesToTry=" << source.cyclesToTry
        << " maxParallel=" << source.maxParallel << " wholeFile=" << source.wholeFile << " netcdf=" << source.netcdf << " custom=" << source.custom << " indexSuffix=" << source.indexSuffix
        << " indexReplaces=" << source.indexReplaces << " defaultDetail=" << source.defaultDetail << " extraMissing=" << source.extraMissing << " warp=" << source.warp.enabled << ":" << source.warp.step << ","
        << source.warp.west << "," << source.warp.south << "," << source.warp.east << "," << source.warp.north << " hasParse=" << static_cast<bool>(source.parseIndex) << " hasSubset=" << static_cast<bool>(source.subsetUrl) << "\n";
    if (source.subsetUrl) {
        out << "subset=" << source.subsetUrl({"20261010", "12"}, 36, {"HGT", "TMP"}, {"500 mb", "2 m above ground"}, GfsData::Box{-130.0, 20.0, -60.0, 55.0}) << "\n";
    }
    if (def->storm) {
        const auto stormy = def->source("09l");
        out << "storm source.id=" << stormy.id << " label=" << stormy.label << "\n";
        for (const char * file : {"", "swath", "trak", "ww3", "storm.atm", "storm.sat"}) {
            out << "storm file=" << file << " url=" << stormy.fileUrl({"20261010", "12"}, 36, file) << "\n";
        }
    }
    const std::vector<GfsData::Run> runs{{"20261010", "00"}, {"20261011", "18"}};
    const std::vector<int> hours{1, 36, 120};
    const std::vector<GfsData::Want> wants{
        {"a", "HGT", "500 mb", "", "", ""}, {"a", "TMP", "2 m above ground", "", "", ""}, {"a", "UGRD", "10 m above ground", "", "", ""}, {"a", "PRMSL", "mean sea level", "", "", ""},
        {"a", "PWAT", "entire atmosphere (considered as a single layer)", "", "", ""}, {"a", "CAPE", "surface", "", "", ""}, {"a", "APCP", "surface", "0-6 hour acc fcst", "", ""},
        {"a", "RH", "1000 mb", "", "", ""}, {"a", "SPFH", "2 m above ground", "", "", ""}, {"a", "WIND", "10 m above ground", "", "", ""},
        {"a", "TMP", "2 m above ground", "", "", "spr"}, {"a", "TMP", "2 m above ground", "", "", "p07"}, {"a", "TMP", "2 m above ground", "", "", "c00"},
        {"a", "PROB", "refsct/refsct_1hr", "", "", ""}, {"a", "PROB", "grefs/grefs_{ee}.4hr;grefs/grefs_{pe}.4hr", "", "", "b2"}, {"a", "PROB", "gefs_mlp/gefsmlp_tor_std", "", "", ""},
        {"a", "sb_cape", "", "", "", ""}, {"a", "HGT", "500 mb", "", "", "mean"}, {"a", "HGT", "500 mb", "", "", "sprd"},
        // the edge cases of the models that were code: GEFS's three sets of files and its members, the REFS's three places, HAFS's track, waves and swath, and the REFS products by name
        {"a", "CAPE", "255-0 mb above ground", "", "", ""}, {"a", "CIN", "surface", "", "", "p30"}, {"a", "GUST", "surface", "", "", "spr"}, {"a", "MSLET", "mean sea level", "", "", "c00"},
        {"a", "HLCY", "3000-0 m above ground", "", "", ""}, {"a", "VIS", "surface", "", "", ""}, {"a", "TMP", "850 mb", "", "", "m002"}, {"a", "TMP", "2 m above ground", "", "", "rrfs"},
        {"a", "TMP", "500 mb", "", "", "rrfs"}, {"a", "REFC", "entire atmosphere", "", "", "ens:avrg"}, {"a", "APCP", "surface", "", "", "ens:eas"}, {"a", "HGT", "500 mb", "", "", "swath"},
        {"a", "varBT", "", "", "", ""}, {"a", "TMP", "2 m above ground", "", "", "trak"}, {"a", "cref", "", "", "", "m001"}, {"a", "cref", "", "", "", ".zgroup"}};
    for (const auto& run : runs) {
        for (const int hour : hours) {
            for (const auto& w : wants) {
                const auto file = source.fileOf ? source.fileOf(w) : std::string{};
                out << run.id() << " f" << hour << " " << w.variable << "|" << w.level << "|" << w.stat << " file=" << file << " url=" << source.fileUrl(run, hour, file);
                if (source.candidates) {
                    out << " candidates=";
                    for (const auto& u : source.candidates(run, hour, file)) {
                        out << u << " ";
                    }
                }
                if (source.valueScale) {
                    out << " scale=" << source.valueScale(w);
                }
                if (source.memberBand && !w.stat.empty()) {
                    out << " band=" << source.memberBand(w.stat);
                }
                out << "\n";
            }
        }
    }
    return out.str();
}

// what a mistake in a file says
static int mistakes() {
    int bad = 0;
    const auto expect = [&bad] (const std::string& text, const std::string& part) {
        const auto parsed = GfsModelFile::parse(text, "test");
        if (parsed.ok || parsed.error.find(part) == std::string::npos) {
            std::printf("FAIL: expected an error with \"%s\" for:\n%s\n got: %s\n", part.c_str(), text.c_str(), parsed.ok ? "(parsed)" : parsed.error.c_str());
            bad++;
        }
    };
    expect("label = x\nurl = http://x/{date}\nhours = 0-6/3\n", "no id");
    expect("id = A\nlabel = x\nhours = 0-6/3\n", "no url");
    expect("id = A\nlabel = x\nurl = http://x\n", "no hours");
    expect("id = A\nlabel = x\nurl = http://x\nhours = 6-0/3\n", "hours is from-to/step");
    expect("id = A\nlabel = x\nurl = http://x\nhours = 0-6/3\ncolour = red\n", "unknown key colour");
    expect("id = A\nlabel = x\nurl = http://x\nhours = 0-6/3\nfile = when depth=3 => a\n", "unknown condition field depth");
    expect("id = A\nlabel = x\nurl = http://x\nhours = 0-6/3\nkind = grid\n", "kind is grib, whole");
    // a file can come from someone else: a place is a web address and nothing more, and no name can end the quoted name GDAL is handed or step out of a folder
    const std::string head = "id = A\nlabel = x\nhours = 0-6/3\n";
    expect(head + "url = file:///etc/passwd\n", "begins with https:// or http://");
    expect(head + "url = /vsicurl/http://x/a\n", "begins with https:// or http://");
    expect(head + "url = /home/me/a.grib2\n", "begins with https:// or http://");
    expect(head + "url = https://{file}.example/a\n", "server of a url is written out");
    expect(head + "url = https://user@x/a\n", "server of a url is written out");
    expect(head + "url = https://x/a\"b\n", "is not allowed");
    expect(head + "url = https://x/a b\n", "no spaces");
    expect(head + "url = https://x/../../a\n", "as a folder");
    expect(head + "url = https://x/a?u=/vsizip/b\n", "/vsi");
    expect(head + "url = https://x/a\nsubset_url = ftp://x/a\n", "subset_url");
    expect(head + "url = https://x/a\nkind = netcdf\nnc_variable = T\":/etc/passwd\n", "nc_variable");
    expect(head + "url = https://x/a\nkind = tar\ntar_member = ../a.grib2\n", "tar_member");
    expect(head + "url = https://x/a\nfile = -config\n", "can not begin with -");
    expect(head + "url = https://x/a\nfile_default = a\\b\n", "file_default");
    const auto good = GfsModelFile::parse("id = A\nlabel = x\nkind = whole\nurl = http://x/{date}/{cycle}/{file}_{hour3}\nfile = when level=\"2 m above ground\" => {variable}_2m\nfile = {variable}\nhours = 0-6/3\n", "test");
    if (!good.ok) {
        std::printf("FAIL: a good file did not parse: %s\n", good.error.c_str());
        bad++;
    } else {
        const auto source = good.def.source("");
        const GfsData::Want w{"a", "TMP", "2 m above ground", "", "", ""};
        if (source.fileOf(w) != "TMP_2m" || source.fileUrl({"20261010", "12"}, 6, source.fileOf(w)) != "http://x/20261010/12/TMP_2m_006") {
            std::printf("FAIL: a good file made the wrong url: %s\n", source.fileUrl({"20261010", "12"}, 6, source.fileOf(w)).c_str());
            bad++;
        }
    }
    // GEOS-FP: the edge cases of the first user-found server (the time in the file name, a name for each variable, Kelvin, the length of a run by cycle)
    const auto * geos = GfsModels::find("GEOS-FP");
    if (geos == nullptr) {
        std::printf("FAIL: no GEOS-FP\n");
        return bad + 1;
    }
    const auto source = geos->source("");
    const std::string url = source.fileUrl({"20261010", "18"}, 12, "tavg1_2d_slv_Nx");   // 12 hours after 18Z crosses midnight; the average is stamped half an hour later
    if (url != "https://portal.nccs.nasa.gov/datashare/gmao/geos-fp/forecast/Y2026/M10/D10/H18/GEOS.fp.fcst.tavg1_2d_slv_Nx.20261010_18%2B20261011_0630.V01.nc4") {
        std::printf("FAIL: GEOS-FP url %s\n", url.c_str());
        bad++;
    }
    const auto named = [&source] (const char * variable, const char * level) { return source.variableOf({"a", variable, level, "", "", ""}); };
    if (named("HGT", "500 mb") != "H500" || named("TMP", "2 m above ground") != "T2M" || named("PRMSL", "mean sea level") != "SLP" || named("VGRD", "10 m above ground") != "V10M") {
        std::printf("FAIL: GEOS-FP variable names\n");
        bad++;
    }
    if (!source.valueOffset || source.valueOffset({"a", "TMP", "850 mb", "", "", ""}) != -273.15 || source.valueOffset({"a", "HGT", "850 mb", "", "", ""}) != 0.0) {
        std::printf("FAIL: GEOS-FP Kelvin\n");
        bad++;
    }
    if (!geos->runLength || geos->runLength(0) != 240 || geos->runLength(12) != 120 || geos->runLength(6) != 30 || geos->runLength(18) != 30) {
        std::printf("FAIL: GEOS-FP run lengths\n");
        bad++;
    }
    return bad;
}

int main(int argc, char ** argv) {
    MyApplication::preferences = new QSettings{"/tmp/wxqt_test_prefs.ini", QSettings::IniFormat};   // the settings the chart code reads: their defaults
    // the models that are written as definition files
    const std::vector<std::string> ids{"GFS", "NBM", "GEFS", "REFS", "HAFSA", "HAFSB", "SPCREFS", "GFS-WAVE", "GEFS-WAVE", "AIGFS", "IFS", "AIFS", "IFS-ENS", "RRFS", "GEPS", "SPCPOST", "SPCGEFS", "SFCOA", "RRFSD", "HREF", "GEOS-FP"};
    std::string all;
    for (const auto& id : ids) {
        all += describe(id);
    }
    if (argc == 3 && std::string{argv[1]} == "--write") {
        std::ofstream{argv[2]} << all;
        std::printf("wrote %s (%zu bytes)\n", argv[2], all.size());
        return 0;
    }
    if (argc != 2) {
        std::printf("usage: modelfile_test [--write] golden.txt\n");
        return 2;
    }
    if (mistakes() != 0) {
        return 1;
    }
    std::ifstream in{argv[1]};
    const std::string golden{std::istreambuf_iterator<char>{in}, std::istreambuf_iterator<char>{}};
    if (golden == all) {
        std::printf("definition files match the golden (%zu bytes)\n", all.size());
        return 0;
    }
    // the first line that differs
    std::istringstream a{golden}, b{all};
    std::string x, y;
    int line = 0;
    while (std::getline(a, x) && std::getline(b, y)) {
        line++;
        if (x != y) {
            std::printf("first difference at line %d\n golden: %s\n now:    %s\n", line, x.c_str(), y.c_str());
            break;
        }
    }
    return 1;
}
