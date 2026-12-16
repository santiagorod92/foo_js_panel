#pragma once
#include <cstddef>
#include <cstdint>
#include <list>
#include <map>
#include <mutex>
#include <string>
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

struct CachedWaveform {
    Waveform wave;
    double duration = 0;
    unsigned sampleRate = 0, channels = 0;
};

std::string encode_waveform(const CachedWaveform& w);
bool decode_waveform(const std::string& bytes, CachedWaveform& w);

class WaveformCache {
public:
    explicit WaveformCache(std::string dir, std::size_t memoryEntries = 64, std::size_t files = 2000);
    bool get(const std::string& key, CachedWaveform& out);
    void put(const std::string& key, const CachedWaveform& w);

private:
    std::string file_for(const std::string& key) const;
    void remember(const std::string& key, const CachedWaveform& w);
    void prune();
    std::string m_dir;
    std::size_t m_memoryEntries, m_files;
    std::mutex m_lock;
    std::list<std::pair<std::string, CachedWaveform>> m_recent;
    std::map<std::string, std::list<std::pair<std::string, CachedWaveform>>::iterator> m_index;
};

}
