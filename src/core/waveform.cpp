#include "waveform.h"
#include <algorithm>
#include <cmath>

namespace jsp {

namespace {
constexpr double kWindowsPerPoint = 8;
}

WaveformBuilder::WaveformBuilder(int points, double lengthSeconds) : m_points(std::clamp(points, 1, 65536)), m_length(lengthSeconds) {}

void WaveformBuilder::add(const float* interleaved, std::size_t frames, unsigned channels, unsigned sampleRate) {
    if (!interleaved || !frames || !channels) return;
    if (!m_blockFrames) {
        const double total = m_length > 0 && sampleRate ? m_length * sampleRate : 0;
        m_blockFrames = total > 0 ? std::max<std::uint64_t>(1, (std::uint64_t)(total / (m_points * kWindowsPerPoint))) : 4096;
        if (total > 0) m_expected = std::max<std::uint64_t>(1, (std::uint64_t)std::ceil(total / (double)m_blockFrames));
    }
    for (std::size_t f = 0; f < frames; ++f) {
        if (m_blocks.empty() || m_inBlock == m_blockFrames) {
            m_blocks.emplace_back();
            m_inBlock = 0;
        }
        Block& b = m_blocks.back();
        for (unsigned c = 0; c < channels; ++c) {
            const float s = interleaved[f * channels + c];
            if (std::fabs(s) > b.peak) b.extreme = s;
            b.peak = std::max(b.peak, std::fabs(s));
            b.sumSquares += (double)s * s;
        }
        b.samples += channels;
        ++m_inBlock;
    }
}

int WaveformBuilder::completed() const {
    if (!m_expected || m_blocks.empty()) return 0;
    const std::uint64_t full = m_blocks.size() - (m_inBlock < m_blockFrames ? 1 : 0);
    if (full >= m_expected) return m_points;
    const std::uint64_t done = ((full + 1) * (std::uint64_t)m_points + m_expected - 1) / m_expected - 1;
    return (int)std::min<std::uint64_t>(done, (std::uint64_t)m_points);
}

void WaveformBuilder::point(int i, std::size_t n, Waveform& w, std::size_t at) const {
    std::size_t from = i * n / m_points, to = (i + 1) * n / m_points;
    if (to <= from) to = std::min(n, from + 1);
    if (from >= n) from = n - 1;
    to = std::min(to, m_blocks.size());
    float peak = 0, extreme = 0;
    double sum = 0, peaks = 0;
    std::uint64_t count = 0;
    std::size_t windows = 0;
    for (std::size_t k = from; k < to; ++k) {
        if (m_blocks[k].peak > peak) extreme = m_blocks[k].extreme;
        peak = std::max(peak, m_blocks[k].peak);
        peaks += m_blocks[k].peak;
        sum += m_blocks[k].sumSquares;
        count += m_blocks[k].samples;
        ++windows;
    }
    w.peaks[at] = std::min(peak, 1.0f);
    w.extremes[at] = std::clamp(extreme, -1.0f, 1.0f);
    w.rms[at] = count ? std::min(1.0f, (float)std::sqrt(sum / count)) : 0.0f;
    w.average[at] = windows ? std::min(1.0f, (float)(peaks / windows)) : 0.0f;
}

Waveform WaveformBuilder::range(int from, int to) const {
    from = std::clamp(from, 0, m_points);
    to = std::clamp(to, from, m_points);
    Waveform w;
    const std::size_t size = to - from;
    w.peaks.assign(size, 0.0f);
    w.rms.assign(size, 0.0f);
    w.extremes.assign(size, 0.0f);
    w.average.assign(size, 0.0f);
    const std::size_t n = m_expected ? (std::size_t)m_expected : m_blocks.size();
    if (!n || m_blocks.empty()) return w;
    for (int i = from; i < to; ++i) point(i, n, w, i - from);
    return w;
}

Waveform WaveformBuilder::finish() const {
    Waveform w;
    w.peaks.assign(m_points, 0.0f);
    w.rms.assign(m_points, 0.0f);
    w.extremes.assign(m_points, 0.0f);
    w.average.assign(m_points, 0.0f);
    const std::size_t n = m_blocks.size();
    if (!n) return w;
    for (int i = 0; i < m_points; ++i) point(i, n, w, i);
    return w;
}

}
