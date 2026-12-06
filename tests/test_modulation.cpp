#include "modulation.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <numeric>
#include <stdexcept>

void check(bool value)
{
    if (!value) {
        throw std::runtime_error("Modulation regression");
    }
}
void check_tones(const std::array<double, 4>& expected,
                 double offset,
                 double asymmetry)
{
    dmr::Modulation modulation;
    constexpr int counts[] = {48, 64, 80, 64};
    for (std::size_t i = 0; i < expected.size(); ++i) {
        for (int j = 0; j < counts[i]; ++j) {
            modulation.symbol(float(offset + expected[i] + (j % 2 ? 12 : -12)));
        }
    }
    const auto& reading = modulation.reading();
    check(reading.valid && reading.tones.has_value());
    const auto& tones = *reading.tones;
    check(tones.center_hz() == offset && tones.asymmetry_hz() == asymmetry);
    for (std::size_t i = 0; i < expected.size(); ++i) {
        check(tones.hz[i] - tones.center_hz() == expected[i]);
    }
}
int main()
{
    dmr::Modulation m;
    for (int i = 0; i < 256; ++i) {
        check(m.symbol(400 + (2 * (i % 4) - 3) * 648) == (i == 255));
    }
    auto r = m.reading();
    check(r.valid && r.display_center == 400 && r.inner == 648 &&
          r.outer() == 1944 && r.rms == 0);
    check(r.tones && r.tones->center_hz() == 400 &&
          r.tones->asymmetry_hz() == 0);
    check_tones({-2100, -620, 820, 1900}, 0, 200);
    check_tones({-2100, -620, 820, 1900}, 750, 200);
    check_tones({-1900, -820, 620, 2100}, -750, -200);
    check_tones({-2100, -540, 540, 2100}, 400, 0);
    auto hist = m.histogram();
    for (int level : {-1944, -648, 648, 1944}) {
        check(hist[int((3500 + level) / 43.75)] == 64);
    }
    for (int i = 0; i < 512; ++i) {
        m.symbol(100);
    }
    check(!m.reading().valid);
    check(m.reading().tones.has_value());
    const auto held_tones = m.reading().tones->hz;
    double center = m.reading().display_center;
    for (int i = 0; i < 256; ++i) {
        m.symbol(100);
    }
    check(m.reading().display_center == center);
    check(m.reading().tones && m.reading().tones->hz == held_tones);
    hist = m.histogram(false);
    check(hist[82] == 512);
    std::array<float, 480> frame{};
    for (int i = 0; i < 10; ++i) {
        m.eye(frame);
    }
    auto pixels = m.eye_density(false);
    check(pixels[150 * 480 + 456] == 200 && pixels[150 * 480 + 457] == 0);
    check(std::accumulate(pixels.begin(), pixels.end(), 0u) == 457 * 200);
    dmr::Modulation edges;
    edges.symbol(-4000);
    edges.symbol(4000);
    edges.symbol(4001);
    auto expanded = edges.histogram(false, 4000);
    check(expanded.front() == 1 && expanded.back() == 1);
    check(std::accumulate(expanded.begin(), expanded.end(), 0u) == 2);
    frame.fill(4000);
    edges.eye(frame);
    check(edges.eye_density(false, 4000)[0] == 24);
    check(edges.eye_density(false, 5000)[30 * 480] == 24);

    dmr::Modulation limited(25);
    frame.fill(4000);
    limited.eye(frame);
    frame.fill(-4000);
    limited.eye(frame);
    auto latest = limited.eye_density(false, 4000);
    check(latest[0] == 1 && latest[299 * 480] == 24);

    dmr::Modulation extended(250);
    for (int i = 0; i < 11; ++i) {
        extended.eye(frame);
    }
    check(extended.eye_density(false, 4000)[299 * 480] == 250);
}
