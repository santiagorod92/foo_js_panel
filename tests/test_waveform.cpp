#include "test.h"
#include "core/waveform.h"

#include <cmath>

using namespace jsp;

TEST("waveform: a quiet half then a loud half gives low then high peaks, RMS below peaks") {
    const unsigned rate = 1000;
    std::vector<float> pcm;
    for (unsigned i = 0; i < rate * 4; ++i) {
        const float amp = i < rate * 2 ? 0.25f : 1.0f;
        const float s = amp * (float)std::sin(2 * 3.14159265358979323846 * 50 * i / rate);
        pcm.push_back(s);
        pcm.push_back(-s);
    }
    WaveformBuilder b(8, 4.0);
    b.add(pcm.data(), pcm.size() / 4, 2, rate);
    b.add(pcm.data() + pcm.size() / 2, pcm.size() / 4, 2, rate);
    const Waveform w = b.finish();
    CHECK_EQ(w.peaks.size(), (size_t)8);
    for (int i = 0; i < 4; ++i) CHECK(std::fabs(w.peaks[i] - 0.25f) < 0.01f);
    for (int i = 4; i < 8; ++i) CHECK(std::fabs(w.peaks[i] - 1.0f) < 0.01f);
    CHECK(std::fabs(w.rms[6] - 0.7071f) < 0.02f);
    CHECK(w.rms[1] < w.peaks[1]);
}

TEST("waveform: an unknown length or a longer track still fills every point") {
    std::vector<float> pcm(10000, 0.5f);
    WaveformBuilder unknown(100, 0);
    unknown.add(pcm.data(), pcm.size(), 1, 44100);
    const Waveform a = unknown.finish();
    CHECK_EQ(a.peaks.size(), (size_t)100);
    CHECK(std::fabs(a.peaks.front() - 0.5f) < 1e-6f && std::fabs(a.peaks.back() - 0.5f) < 1e-6f);
    WaveformBuilder empty(10, 3);
    const Waveform e = empty.finish();
    CHECK_EQ(e.peaks.size(), (size_t)10);
    CHECK_EQ(e.peaks[3], 0.0f);
    WaveformBuilder clamp(0, 1);
    clamp.add(pcm.data(), 100, 1, 100);
    CHECK_EQ(clamp.finish().peaks.size(), (size_t)1);
}

TEST("waveform: average is the mean of each point's window peaks, and completed points arrive while decoding") {
    const unsigned rate = 800;
    std::vector<float> pcm(rate * 2, 0.0f);
    for (std::size_t i = 0; i < pcm.size(); ++i) pcm[i] = (i / 100) % 2 ? 0.8f : 0.2f;
    WaveformBuilder b(2, 2.0);
    b.add(pcm.data(), rate, 1, rate);
    CHECK_EQ(b.completed(), 1);
    const Waveform head = b.range(0, 1);
    CHECK_EQ(head.average.size(), (size_t)1);
    CHECK(std::fabs(head.average[0] - 0.5f) < 1e-5f);
    CHECK(std::fabs(head.peaks[0] - 0.8f) < 1e-5f);
    b.add(pcm.data() + rate, rate, 1, rate);
    CHECK_EQ(b.completed(), 2);
    const Waveform w = b.finish();
    CHECK(std::fabs(w.average[1] - 0.5f) < 1e-5f);
    CHECK(std::fabs(w.average[0] - head.average[0]) < 1e-6f);
    WaveformBuilder unknown(4, 0);
    unknown.add(pcm.data(), pcm.size(), 1, rate);
    CHECK_EQ(unknown.completed(), 0);
}
