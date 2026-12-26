#include "test.h"
#include "core/speed.h"

#include <cmath>
#include <vector>

using namespace jsp;
using pui::mcp::Json;

namespace {

constexpr unsigned kRate = 48000;

std::vector<float> sine(double freq, std::size_t frames, double amp = 0.5) {
    std::vector<float> pcm(frames * 2);
    for (std::size_t i = 0; i < frames; i++) pcm[i * 2] = pcm[i * 2 + 1] = (float)(amp * std::sin(2 * 3.14159265358979323846 * freq * (double)i / kRate));
    return pcm;
}

std::vector<float> run(const SpeedSettings& s, const std::vector<float>& in, std::size_t chunk = 4096) {
    SpeedProcessor p;
    p.configure(s, kRate, 2);
    std::vector<float> out;
    const std::size_t frames = in.size() / 2;
    for (std::size_t at = 0; at < frames; at += chunk) p.process(in.data() + at * 2, std::min(chunk, frames - at), out);
    p.drain(out);
    return out;
}

double frequency(const std::vector<float>& pcm) {
    const std::size_t frames = pcm.size() / 2, from = frames / 4, to = frames * 3 / 4;
    int crossings = 0;
    for (std::size_t i = from + 1; i < to; i++)
        if ((pcm[(i - 1) * 2] < 0) != (pcm[i * 2] < 0)) crossings++;
    return crossings / 2.0 * kRate / (double)(to - from);
}

double rms(const std::vector<float>& pcm) {
    const std::size_t frames = pcm.size() / 2, from = frames / 4, to = frames * 3 / 4;
    double s = 0;
    for (std::size_t i = from; i < to; i++) s += (double)pcm[i * 2] * pcm[i * 2];
    return std::sqrt(s / (double)(to - from));
}

Json parse(const char* text) {
    Json j;
    Json::parse(text, j);
    return j;
}

}

TEST("speed: rates are clamped to 0.5-2x and rounded, semitones follow the rate") {
    SpeedSettings s = speed_apply({}, parse(R"({"rate":3})"));
    CHECK_EQ(s.rate, 2.0);
    s = speed_apply(s, parse(R"({"rate":0.1,"keepPitch":true})"));
    CHECK_EQ(s.rate, 0.5);
    CHECK(s.keepPitch);
    s = speed_apply(s, parse(R"({"rate":1.234})"));
    CHECK_EQ(s.rate, 1.23);
    s = speed_apply(s, parse(R"({"semitones":12})"));
    CHECK_EQ(s.rate, 2.0);
    CHECK_EQ(speed_to_json(s)["semitones"].as_number(), 12.0);
    s = speed_apply(s, parse(R"({"rate":1.003})"));
    CHECK(!speed_active(s));
}

TEST("speed: varispeed changes length and pitch together") {
    const std::vector<float> in = sine(1000, kRate * 2);
    for (double rate : { 1.5, 0.75 }) {
        const std::vector<float> out = run({ rate, false }, in);
        const double frames = (double)(out.size() / 2), want = kRate * 2.0 / rate;
        CHECK(std::fabs(frames - want) < 64);
        CHECK(std::fabs(frequency(out) - 1000 * rate) < 1000 * rate * 0.01);
        CHECK(std::fabs(rms(out) - 0.5 / std::sqrt(2.0)) < 0.02);
    }
}

TEST("speed: time-stretch changes length and keeps the pitch") {
    const std::vector<float> in = sine(440, kRate * 2);
    for (double rate : { 1.25, 0.8 }) {
        const std::vector<float> out = run({ rate, true }, in, 1000);
        const double frames = (double)(out.size() / 2), want = kRate * 2.0 / rate;
        CHECK(std::fabs(frames - want) < 64);
        CHECK(std::fabs(frequency(out) - 440) < 440 * 0.02);
        CHECK(std::fabs(rms(out) - 0.5 / std::sqrt(2.0)) < 0.05);
    }
}

TEST("speed: chunk sizes don't change the varispeed output") {
    const std::vector<float> in = sine(700, kRate);
    const std::vector<float> a = run({ 1.1, false }, in, 512), b = run({ 1.1, false }, in, 7777);
    CHECK_EQ(a.size(), b.size());
    double diff = 0;
    for (std::size_t i = 0; i < a.size() && i < b.size(); i++) diff = std::max(diff, (double)std::fabs(a[i] - b[i]));
    CHECK(diff < 1e-5);
}

TEST("speed: a reset processor is idle and drains nothing") {
    SpeedProcessor p;
    p.configure({ 1.5, false }, kRate, 2);
    std::vector<float> out;
    p.drain(out);
    CHECK(p.idle());
    CHECK(out.empty());
}
