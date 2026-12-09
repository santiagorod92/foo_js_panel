#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>

namespace jsp {

struct Waveform {
    std::vector<float> peaks, rms, extremes;
};

class WaveformBuilder {
public:
    WaveformBuilder(int points, double lengthSeconds);
    void add(const float* interleaved, std::size_t frames, unsigned channels, unsigned sampleRate);
    Waveform finish();

private:
    struct Block {
        float peak = 0, extreme = 0;
        double sumSquares = 0;
        std::uint64_t samples = 0;
    };
    int m_points;
    double m_length;
    std::uint64_t m_blockFrames = 0, m_inBlock = 0;
    std::vector<Block> m_blocks;
};

}
