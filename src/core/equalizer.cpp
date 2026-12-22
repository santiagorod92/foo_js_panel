#include "equalizer.h"

#include <algorithm>
#include <cmath>

namespace jsp {

using pui::mcp::Json;

const std::array<double, 10> kEqFrequencies = { 31, 62, 125, 250, 500, 1000, 2000, 4000, 8000, 16000 };

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kGraphicQ = 1.41;
constexpr double kMaxBandGain = 18, kMaxPreamp = 12;
constexpr std::size_t kMaxBands = 32;

bool known_type(const std::string& t) { return t == "peak" || t == "lowshelf" || t == "highshelf" || t == "lowcut" || t == "highcut"; }

bool audible(const EqBand& b) { return b.on && (b.type == "lowcut" || b.type == "highcut" || std::fabs(b.gain) > 1e-6); }

double number(const Json& v, double fallback, double lo, double hi) { return v.is_number() && std::isfinite(v.as_number()) ? std::clamp(v.as_number(), lo, hi) : fallback; }

EqBand band_from(const Json& j) {
    EqBand b;
    if (j["type"].is_string() && known_type(j["type"].as_string())) b.type = j["type"].as_string();
    b.freq = number(j["freq"], b.freq, 10, 24000);
    b.gain = number(j["gain"], b.gain, -kMaxBandGain, kMaxBandGain);
    b.q = number(j["q"], b.q, 0.05, 40);
    b.on = j["on"].as_bool(true);
    return b;
}

std::vector<EqBand> graphic_bands(const std::array<double, 10>& g, bool all) {
    std::vector<EqBand> out;
    for (std::size_t i = 0; i < g.size(); i++) {
        EqBand b;
        b.freq = kEqFrequencies[i];
        b.gain = g[i];
        b.q = kGraphicQ;
        b.on = all || std::fabs(g[i]) > 1e-6;
        out.push_back(b);
    }
    return out;
}

}

std::vector<EqBand> eq_bands(const EqSettings& s) { return s.mode == "parametric" ? s.bands : graphic_bands(s.graphic, false); }

std::array<double, 5> eq_design(const EqBand& b, double rate) {
    const double f = std::clamp(b.freq, 10.0, rate * 0.49), q = std::clamp(b.q, 0.05, 40.0);
    const double A = std::pow(10, b.gain / 40), w = 2 * kPi * f / rate, c = std::cos(w), s = std::sin(w), al = s / (2 * q), sa = 2 * std::sqrt(A) * al;
    double b0, b1, b2, a0, a1, a2;
    if (b.type == "lowshelf") {
        b0 = A * ((A + 1) - (A - 1) * c + sa), b1 = 2 * A * ((A - 1) - (A + 1) * c), b2 = A * ((A + 1) - (A - 1) * c - sa);
        a0 = (A + 1) + (A - 1) * c + sa, a1 = -2 * ((A - 1) + (A + 1) * c), a2 = (A + 1) + (A - 1) * c - sa;
    } else if (b.type == "highshelf") {
        b0 = A * ((A + 1) + (A - 1) * c + sa), b1 = -2 * A * ((A - 1) + (A + 1) * c), b2 = A * ((A + 1) + (A - 1) * c - sa);
        a0 = (A + 1) - (A - 1) * c + sa, a1 = 2 * ((A - 1) - (A + 1) * c), a2 = (A + 1) - (A - 1) * c - sa;
    } else if (b.type == "lowcut") {
        b0 = (1 + c) / 2, b1 = -(1 + c), b2 = (1 + c) / 2, a0 = 1 + al, a1 = -2 * c, a2 = 1 - al;
    } else if (b.type == "highcut") {
        b0 = (1 - c) / 2, b1 = 1 - c, b2 = (1 - c) / 2, a0 = 1 + al, a1 = -2 * c, a2 = 1 - al;
    } else {
        b0 = 1 + al * A, b1 = -2 * c, b2 = 1 - al * A, a0 = 1 + al / A, a1 = -2 * c, a2 = 1 - al / A;
    }
    return { b0 / a0, b1 / a0, b2 / a0, a1 / a0, a2 / a0 };
}

double eq_response_db(const std::vector<EqBand>& bands, double freq, double rate) {
    const double w = 2 * kPi * freq / rate, c1 = std::cos(w), s1 = -std::sin(w), c2 = std::cos(2 * w), s2 = -std::sin(2 * w);
    double db = 0;
    for (const EqBand& b : bands) {
        if (!audible(b)) continue;
        const auto q = eq_design(b, rate);
        const double nr = q[0] + q[1] * c1 + q[2] * c2, ni = q[1] * s1 + q[2] * s2, dr = 1 + q[3] * c1 + q[4] * c2, di = q[3] * s1 + q[4] * s2;
        db += 10 * std::log10(std::max(1e-24, (nr * nr + ni * ni) / (dr * dr + di * di)));
    }
    return db;
}

double eq_peak_db(const std::vector<EqBand>& bands, double rate) {
    double peak = 0;
    for (int i = 0; i <= 240; i++) peak = std::max(peak, eq_response_db(bands, 20 * std::pow(1000, i / 240.0), rate));
    return peak;
}

double eq_output_gain_db(const EqSettings& s) { return s.preamp - (s.autoGain ? eq_peak_db(eq_bands(s)) : 0); }

Json eq_to_json(const EqSettings& s) {
    Json graphic = Json::array(), bands = Json::array();
    for (double g : s.graphic) graphic.push(g);
    for (const EqBand& b : s.bands) bands.push(Json::object().set("type", b.type).set("freq", b.freq).set("gain", b.gain).set("q", b.q).set("on", b.on));
    return Json::object()
        .set("enabled", s.enabled)
        .set("mode", s.mode)
        .set("graphic", graphic)
        .set("bands", bands)
        .set("preamp", s.preamp)
        .set("autoGain", s.autoGain)
        .set("preset", s.preset);
}

EqSettings eq_apply(EqSettings s, const Json& patch) {
    if (!patch.is_object()) return s;
    if (patch["enabled"].is_bool()) s.enabled = patch["enabled"].as_bool();
    if (patch["autoGain"].is_bool()) s.autoGain = patch["autoGain"].as_bool();
    s.preamp = number(patch["preamp"], s.preamp, -kMaxPreamp, kMaxPreamp);
    if (patch["preset"].is_string()) s.preset = patch["preset"].as_string().substr(0, 200);
    if (patch["graphic"].is_array())
        for (std::size_t i = 0; i < s.graphic.size() && i < patch["graphic"].items().size(); i++)
            s.graphic[i] = number(patch["graphic"].items()[i], 0, -kMaxBandGain, kMaxBandGain);
    if (patch["bands"].is_array()) {
        s.bands.clear();
        for (const Json& b : patch["bands"].items())
            if (b.is_object() && s.bands.size() < kMaxBands) s.bands.push_back(band_from(b));
    }
    if (patch["mode"].is_string() && (patch["mode"].as_string() == "graphic" || patch["mode"].as_string() == "parametric")) {
        s.mode = patch["mode"].as_string();
        if (s.mode == "parametric" && s.bands.empty()) s.bands = graphic_bands(s.graphic, true);
    }
    return s;
}

void EqFilter::configure(const EqSettings& s, unsigned rate, unsigned channels) {
    std::vector<Stage> previous = std::move(m_stages);
    const bool keep = channels == m_channels;
    m_stages.clear();
    m_channels = channels;
    m_active = s.enabled && rate > 0 && channels > 0;
    if (!m_active) return;
    for (const EqBand& b : eq_bands(s))
        if (audible(b)) m_stages.push_back({ eq_design(b, rate), std::vector<std::array<double, 2>>(channels, { 0, 0 }) });
    if (keep && previous.size() == m_stages.size())
        for (std::size_t i = 0; i < m_stages.size(); i++) m_stages[i].z = previous[i].z;
    m_gain = std::pow(10, eq_output_gain_db(s) / 20);
    m_active = !m_stages.empty() || std::fabs(m_gain - 1) > 1e-9;
}

void EqFilter::reset() {
    for (Stage& st : m_stages)
        for (auto& z : st.z) z = { 0, 0 };
}

}
