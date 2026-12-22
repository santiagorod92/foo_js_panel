#include "test.h"
#include "core/equalizer.h"

#include <cmath>
#include <vector>

using namespace jsp;
using pui::mcp::Json;

namespace {

double sine_gain(EqFilter& f, double freq, unsigned rate) {
    const std::size_t n = rate;
    std::vector<float> pcm(n * 2);
    for (std::size_t i = 0; i < n; i++) pcm[i * 2] = pcm[i * 2 + 1] = (float)(0.25 * std::sin(2 * 3.14159265358979323846 * freq * i / rate));
    f.process(pcm.data(), n);
    double peak = 0;
    for (std::size_t i = n / 2; i < n; i++) peak = std::max(peak, (double)std::fabs(pcm[i * 2 + 1]));
    return 20 * std::log10(peak / 0.25);
}

Json parse(const char* text) {
    Json j;
    Json::parse(text, j);
    return j;
}

}

TEST("equalizer: a flat or switched off equalizer leaves the audio alone") {
    EqSettings s;
    s.enabled = true;
    EqFilter f;
    f.configure(s, 48000, 2);
    CHECK(!f.active());
    s.graphic[5] = 6;
    s.enabled = false;
    f.configure(s, 48000, 2);
    CHECK(!f.active());
    float pcm[4] = { 0.5f, -0.5f, 0.25f, -0.25f };
    f.process(pcm, 2);
    CHECK_EQ(pcm[0], 0.5f);
    CHECK_EQ(pcm[3], -0.25f);
}

TEST("equalizer: a graphic band lifts its own frequency and leaves far ones close to unchanged") {
    EqSettings s;
    s.enabled = true;
    s.graphic[5] = 6;
    CHECK(std::fabs(eq_response_db(eq_bands(s), 1000, 48000) - 6) < 0.05);
    EqFilter f;
    f.configure(s, 48000, 2);
    CHECK(f.active());
    CHECK(std::fabs(sine_gain(f, 1000, 48000) - 6) < 0.2);
    f.reset();
    CHECK(std::fabs(sine_gain(f, 60, 48000)) < 0.3);
}

TEST("equalizer: auto gain takes the curve's peak off the preamp") {
    EqSettings s;
    s.enabled = true;
    s.graphic[0] = 6;
    s.preamp = 2;
    CHECK(std::fabs(eq_output_gain_db(s) - 2) < 1e-9);
    s.autoGain = true;
    const double peak = eq_peak_db(eq_bands(s));
    CHECK(peak > 5.5 && peak < 6.6);
    CHECK(std::fabs(eq_output_gain_db(s) - (2 - peak)) < 1e-9);
}

TEST("equalizer: a parametric low cut removes rumble, a high shelf lifts the top") {
    EqSettings s = eq_apply(EqSettings{}, parse(R"({"enabled":true,"mode":"parametric","bands":[{"type":"lowcut","freq":100,"q":0.71},{"type":"highshelf","freq":8000,"gain":4,"q":0.71}]})"));
    CHECK(eq_response_db(eq_bands(s), 20, 48000) < -20);
    CHECK(std::fabs(eq_response_db(eq_bands(s), 1000, 48000)) < 0.5);
    CHECK(std::fabs(eq_response_db(eq_bands(s), 20000, 48000) - 4) < 0.3);
}

TEST("equalizer: a patch is checked and clamped, and parametric mode starts from the graphic curve") {
    EqSettings s = eq_apply(EqSettings{}, parse(R"({"graphic":[30,-30,1],"preamp":99,"autoGain":true,"preset":"rock","enabled":"yes"})"));
    CHECK_EQ(s.graphic[0], 18.0);
    CHECK_EQ(s.graphic[1], -18.0);
    CHECK_EQ(s.graphic[2], 1.0);
    CHECK_EQ(s.preamp, 12.0);
    CHECK(s.autoGain);
    CHECK(!s.enabled);
    CHECK_EQ(s.preset, std::string("rock"));
    s = eq_apply(s, parse(R"({"mode":"parametric"})"));
    CHECK_EQ(s.mode, std::string("parametric"));
    CHECK_EQ(s.bands.size(), (size_t)10);
    CHECK_EQ(s.bands[0].freq, 31.0);
    CHECK_EQ(s.bands[0].gain, 18.0);
    s = eq_apply(s, parse(R"({"bands":[{"type":"wobble","freq":5,"gain":3,"q":100,"on":false}],"mode":"bogus"})"));
    CHECK_EQ(s.mode, std::string("parametric"));
    CHECK_EQ(s.bands.size(), (size_t)1);
    CHECK_EQ(s.bands[0].type, std::string("peak"));
    CHECK_EQ(s.bands[0].freq, 10.0);
    CHECK_EQ(s.bands[0].q, 40.0);
    CHECK(!s.bands[0].on);
    const Json j = eq_to_json(s);
    const EqSettings back = eq_apply(EqSettings{}, j);
    CHECK_EQ(back.bands.size(), (size_t)1);
    CHECK_EQ(back.mode, std::string("parametric"));
    CHECK_EQ(back.preset, std::string("rock"));
}
