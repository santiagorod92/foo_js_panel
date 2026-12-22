#pragma once
#include "mcp/json.h"

#include <array>
#include <cstddef>
#include <string>
#include <vector>

namespace jsp {

struct EqBand {
    std::string type = "peak";
    double freq = 1000, gain = 0, q = 1;
    bool on = true;
};

struct EqSettings {
    bool enabled = false;
    std::string mode = "graphic";
    std::array<double, 10> graphic{};
    std::vector<EqBand> bands;
    double preamp = 0;
    bool autoGain = false;
    std::string preset = "flat";
};

extern const std::array<double, 10> kEqFrequencies;

std::vector<EqBand> eq_bands(const EqSettings& s);
std::array<double, 5> eq_design(const EqBand& b, double rate);
double eq_response_db(const std::vector<EqBand>& bands, double freq, double rate);
double eq_peak_db(const std::vector<EqBand>& bands, double rate = 48000);
double eq_output_gain_db(const EqSettings& s);

pui::mcp::Json eq_to_json(const EqSettings& s);
EqSettings eq_apply(EqSettings s, const pui::mcp::Json& patch);

class EqFilter {
public:
    void configure(const EqSettings& s, unsigned rate, unsigned channels);
    bool active() const { return m_active; }
    template <typename Sample>
    void process(Sample* interleaved, std::size_t frames) {
        if (!m_active) return;
        for (std::size_t f = 0; f < frames; f++) {
            Sample* frame = interleaved + f * m_channels;
            for (unsigned ch = 0; ch < m_channels; ch++) {
                double x = frame[ch];
                for (Stage& st : m_stages) {
                    auto& z = st.z[ch];
                    const double y = st.c[0] * x + z[0];
                    z[0] = st.c[1] * x - st.c[3] * y + z[1];
                    z[1] = st.c[2] * x - st.c[4] * y;
                    x = y;
                }
                frame[ch] = (Sample)(x * m_gain);
            }
        }
    }
    void reset();

private:
    struct Stage {
        std::array<double, 5> c{};
        std::vector<std::array<double, 2>> z;
    };
    std::vector<Stage> m_stages;
    double m_gain = 1;
    unsigned m_channels = 0;
    bool m_active = false;
};

}
