// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

// The BUFKIT reader on a made-up file: the soundings, and the surface part that follows them (its names and values run over several lines; -9999 is "none").
#include <cmath>
#include <cstdio>
#include <string>
#include "sounding/UtilityBufkit.h"

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); failures++; } } while (false)

int main() {
    std::string text = "SNPARM = PRES;TMPC\n\n";
    const char * times[] = {"261223/1200", "261223/1300", "261223/1400", "261223/1500"};
    for (int h = 0; h < 4; h++) {
        text += std::string{"STID = TEST STNM = 1 TIME = "} + times[h] + "\nSLAT = 40.00 SLON = -100.00 SELV = 300.0\nSTIM = " + std::to_string(h) + "\n\nPRES TMPC TMWC DWPC THTE DRCT SKNT OMEG\nCFRL HGHT\n";
        for (int i = 0; i < 10; i++) {
            text += std::to_string(980 - 50 * i) + ".00 " + std::to_string(10 - 5 * i) + ".00 0.00 " + std::to_string(5 - 5 * i) + ".00 300.00 200.00 10.00 0.00\n0.00 " + std::to_string(300 + 450 * i) + ".00\n";
        }
        text += "\n";
    }
    text += "STN YYMMDD/HHMM PMSL PRES P01M\nLCLD MCLD HCLD T2MS\n"
            "1 261223/1200 1015.00 980.00 -9999.00\n10.00 60.00 0.00 10.00\n"
            "1 261223/1300 -99.99 980.00 1.00\n-9999.00 -9999.00 -9999.00 10.00\n"
            "1 261223/1400 1016.00 981.00 2.50\n0.00 0.00 0.00 -5.00\n"
            "1 261223/1500 1017.00 982.00 0.50\n100.00 0.00 0.00 9.00\n";
    UtilityBufkit::Run run;
    std::string error;
    CHECK(UtilityBufkit::parse(text, run, error));
    CHECK(run.profiles.size() == 4 && run.surface.size() == 4 && run.runTime == "261223/1200");
    for (const auto& profile : run.profiles) {   // the surface part is no level of the last sounding
        CHECK(profile.size() == 10);
    }
    CHECK(run.surface["261223/1200"].seaLevelPressure == 1015.0 && !run.surface["261223/1200"].seaLevelComputed);
    CHECK(run.surface["261223/1200"].cloud == 60.0 && std::isnan(run.surface["261223/1200"].precipitation));
    const auto& made = run.surface["261223/1300"];
    CHECK(made.seaLevelComputed && std::abs(made.seaLevelPressure - 1015.9) < 0.3 && std::isnan(made.cloud));
    CHECK(std::abs(run.precipitationTo("261223/1500", 3) - 4.0) < 1e-9 && std::abs(run.precipitationTo("261223/1500", 1) - 0.5) < 1e-9);
    CHECK(std::isnan(run.precipitationTo("261223/1500", 4)) && std::isnan(run.precipitationTo("261224/0000", 3)));   // before the run began; not in it
    CHECK(UtilityBufkit::parse(text.substr(0, text.find("STN YYMMDD")), run, error) && run.surface.empty() && run.profiles.size() == 4);
    std::printf(failures == 0 ? "bufkit: all checks passed\n" : "bufkit: %d failed\n", failures);
    return failures == 0 ? 0 : 1;
}
