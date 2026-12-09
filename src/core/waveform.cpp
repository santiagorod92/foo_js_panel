#include "waveform.h"
#include <algorithm>
#include <cmath>

namespace jsp {

WaveformBuilder::WaveformBuilder(int points, double lengthSeconds) : m_points(std::clamp(points, 1, 65536)), m_length(lengthSeconds) {}

void WaveformBuilder::add(const float* interleaved, std::size_t frames, unsigned channels, unsigned sampleRate) {
    if (!interleaved || !frames || !channels) return;
    if (!m_blockFrames) {
        const double total = m_length > 0 && sampleRate ? m_length * sampleRate : 0;
        m_blockFrames = total > 0 ? std::max<std::uint64_t>(1, (std::uint64_t)(total / (m_points * 4.0))) : 4096;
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

Waveform WaveformBuilder::finish() {
    Waveform w;
    w.peaks.assign(m_points, 0.0f);
    w.rms.assign(m_points, 0.0f);
    w.extremes.assign(m_points, 0.0f);
    const std::size_t n = m_blocks.size();
    if (!n) return w;
    for (int i = 0; i < m_points; ++i) {
        std::size_t from = i * n / m_points, to = (i + 1) * n / m_points;
        if (to <= from) to = std::min(n, from + 1);
        if (from >= n) from = n - 1;
        float peak = 0, extreme = 0;
        double sum = 0;
        std::uint64_t count = 0;
        for (std::size_t k = from; k < to; ++k) {
            if (m_blocks[k].peak > peak) extreme = m_blocks[k].extreme;
            peak = std::max(peak, m_blocks[k].peak);
            sum += m_blocks[k].sumSquares;
            count += m_blocks[k].samples;
        }
        w.peaks[i] = std::min(peak, 1.0f);
        w.extremes[i] = std::clamp(extreme, -1.0f, 1.0f);
        w.rms[i] = count ? std::min(1.0f, (float)std::sqrt(sum / count)) : 0.0f;
    }
    return w;
}

}
