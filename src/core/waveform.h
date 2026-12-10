#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>

namespace jsp {

struct Waveform {
    std::vector<float> peaks, rms, extremes, average;
};

class WaveformBuilder {
public:
    WaveformBuilder(int points, double lengthSeconds);
    void add(const float* interleaved, std::size_t frames, unsigned channels, unsigned sampleRate);
    int completed() const;
    Waveform range(int from, int to) const;
    Waveform finish() const;

private:
    struct Block {
        float peak = 0, extreme = 0;
        double sumSquares = 0;
        std::uint64_t samples = 0;
    };
    void point(int i, std::size_t blocks, Waveform& w, std::size_t at) const;
    int m_points;
    double m_length;
    std::uint64_t m_blockFrames = 0, m_inBlock = 0, m_expected = 0;
    std::vector<Block> m_blocks;
};

}
