#pragma once
#include "mcp/json.h"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace jsp {

struct SpeedSettings {
    double rate = 1;
    bool keepPitch = false;
};

inline constexpr double kSpeedMin = 0.5, kSpeedMax = 2;

bool speed_active(const SpeedSettings& s);
pui::mcp::Json speed_to_json(const SpeedSettings& s);
SpeedSettings speed_apply(SpeedSettings s, const pui::mcp::Json& patch);

class SpeedProcessor {
public:
    void configure(const SpeedSettings& s, unsigned sampleRate, unsigned channels);
    void process(const float* in, std::size_t frames, std::vector<float>& out);
    void drain(std::vector<float>& out);
    void reset();
    bool idle() const;
    double latency_seconds() const;

private:
    void resample(std::vector<float>& out);
    void stretch(std::vector<float>& out);
    void trim(std::int64_t keepFrom);
    float at(std::int64_t frame, unsigned ch) const;

    SpeedSettings m_settings;
    unsigned m_rate = 0, m_channels = 0;
    std::vector<float> m_in;
    std::int64_t m_base = 0, m_end = 0, m_fed = 0, m_made = 0;
    double m_pos = 0;
    int m_taps = 0;
    double m_cutoff = 1;
    std::vector<float> m_ola, m_window;
    std::size_t m_frame = 0, m_hop = 0, m_seek = 0, m_skip = 0;
    std::int64_t m_prev = 0;
    bool m_first = true;
};

}
