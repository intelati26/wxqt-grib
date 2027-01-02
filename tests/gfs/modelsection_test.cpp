// The slicing of a model's columns along a line (ModelSection). No network.
#include "mapkit/ModelSection.h"
#include <cmath>
#include <cstdio>

static int failures = 0;
#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); failures++; } } while (0)
static bool close(double a, double b, double tol) { return std::abs(a - b) <= tol; }

static SoundingProfile column(double ground, double surfaceT) {
    SoundingProfile p;
    for (const double hPa : {ground, 500.0, 250.0}) {
        p.pres.push_back(hPa);
        p.tmpc.push_back(hPa == ground ? surfaceT : hPa == 500.0 ? -20.0 : -50.0);
        p.dwpc.push_back(hPa == ground ? surfaceT : hPa == 500.0 ? -30.0 : -9999.0);
        p.wspd.push_back(hPa == ground ? 10.0 : 50.0);
        p.wdir.push_back(270.0);
        p.hght.push_back(0.0);
    }
    return p;
}

int main() {
    const auto line = ModelSection::places({30.0, -100.0}, {50.0, -80.0}, 5);
    CHECK(line.size() == 5 && close(line.front().first, 30.0, 1e-9) && close(line.back().first, 50.0, 1e-9) && close(line[2].second, -90.0, 1e-9));
    CHECK(line[2].first > 40.0 && line[2].first < 41.5);   // the middle of the drawn line on Mercator, a little north of 40

    const auto low = column(1000.0, 20.0), high = column(800.0, 10.0);
    CHECK(close(ModelSection::value(low, ModelSection::Temperature, 1000.0), 20.0, 1e-9));
    CHECK(close(ModelSection::value(low, ModelSection::Temperature, std::sqrt(1000.0 * 500.0)), 0.0, 1e-9));   // half way by the logarithm
    CHECK(std::isnan(ModelSection::value(low, ModelSection::Temperature, 1010.0)));                           // under the ground
    CHECK(std::isnan(ModelSection::value(low, ModelSection::Temperature, 200.0)));                            // above the top
    CHECK(close(ModelSection::value(low, ModelSection::Humidity, 1000.0), 100.0, 1e-6));
    CHECK(ModelSection::value(low, ModelSection::Humidity, 500.0) > 35.0 && ModelSection::value(low, ModelSection::Humidity, 500.0) < 45.0);
    CHECK(std::isnan(ModelSection::value(low, ModelSection::Humidity, 300.0)));                               // no dew point up there
    CHECK(close(ModelSection::value(low, ModelSection::Theta, 500.0), 253.15 * std::pow(2.0, 0.2857), 0.01));
    CHECK(close(ModelSection::value(low, ModelSection::Wind, 500.0), 50.0, 1e-9));

    const std::vector<SoundingProfile> two{low, high};
    CHECK(close(ModelSection::at(two, 0.5, ModelSection::Temperature, 500.0), -20.0, 1e-9));
    CHECK(close(ModelSection::ground(two, 0.0), 1000.0, 1e-9) && close(ModelSection::ground(two, 0.5), 900.0, 1e-9) && close(ModelSection::ground(two, 1.0), 800.0, 1e-9));
    CHECK(!std::isnan(ModelSection::at(two, 0.25, ModelSection::Temperature, 900.0)));   // only the nearer column reaches there
    CHECK(std::isnan(ModelSection::at(two, 0.75, ModelSection::Temperature, 900.0)));
    CHECK(std::isnan(ModelSection::at({}, 0.5, ModelSection::Temperature, 500.0)) && std::isnan(ModelSection::ground({SoundingProfile{}}, 0.0)));

    if (failures == 0) {
        std::printf("modelsection: all ok\n");
    }
    return failures == 0 ? 0 : 1;
}
