#include "core/speed.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace jsp {

using pui::mcp::Json;

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr int kZeros = 16;
constexpr int kTableStep = 512;

const std::vector<float>& sinc_table() {
    static const std::vector<float> table = [] {
        std::vector<float> t(kZeros * kTableStep + 2);
        for (std::size_t i = 0; i < t.size(); i++) {
            const double u = (double)i / kTableStep;
            if (u >= kZeros) continue;
            const double s = u == 0 ? 1 : std::sin(kPi * u) / (kPi * u);
            const double w = 0.42 + 0.5 * std::cos(kPi * u / kZeros) + 0.08 * std::cos(2 * kPi * u / kZeros);
            t[i] = (float)(s * w);
        }
        return t;
    }();
    return table;
}

float kernel(double u) {
    const std::vector<float>& t = sinc_table();
    const double x = std::fabs(u) * kTableStep;
    const std::size_t i = (std::size_t)x;
    if (i + 1 >= t.size()) return 0;
    const double f = x - (double)i;
    return (float)(t[i] + (t[i + 1] - t[i]) * f);
}

double clamp_rate(double r) {
    if (!(r == r)) return 1;
    r = std::round(std::clamp(r, kSpeedMin, kSpeedMax) * 100) / 100;
    return std::fabs(r - 1) < 0.005 ? 1 : r;
}

}

bool speed_active(const SpeedSettings& s) { return s.rate != 1; }

Json speed_to_json(const SpeedSettings& s) {
    return Json::object()
        .set("rate", s.rate)
        .set("semitones", std::round(12 * std::log2(s.rate) * 100) / 100 + 0.0)
        .set("keepPitch", s.keepPitch)
        .set("min", kSpeedMin)
        .set("max", kSpeedMax);
}

SpeedSettings speed_apply(SpeedSettings s, const Json& patch) {
    if (!patch.is_object()) return s;
    if (patch["rate"].is_number()) s.rate = clamp_rate(patch["rate"].as_number());
    else if (patch["semitones"].is_number()) s.rate = clamp_rate(std::pow(2.0, patch["semitones"].as_number() / 12));
    if (patch["keepPitch"].is_bool()) s.keepPitch = patch["keepPitch"].as_bool();
    return s;
}

void SpeedProcessor::configure(const SpeedSettings& s, unsigned sampleRate, unsigned channels) {
    const bool same = sampleRate == m_rate && channels == m_channels && s.keepPitch == m_settings.keepPitch;
    m_settings = s;
    if (!s.keepPitch) {
        m_cutoff = std::min(1.0, 1.0 / s.rate) * 0.97;
        m_taps = (int)std::ceil(kZeros / m_cutoff);
    }
    if (same) return;
    m_rate = sampleRate;
    m_channels = channels;
    reset();
}

void SpeedProcessor::reset() {
    m_in.clear();
    m_fed = 0;
    m_made = 0;
    m_skip = 0;
    m_first = true;
    if (!m_channels || !m_rate) return;
    if (m_settings.keepPitch) {
        m_frame = (std::size_t)std::lround(0.04 * m_rate) & ~(std::size_t)1;
        if (m_frame < 16) m_frame = 16;
        m_hop = m_frame / 2;
        m_seek = (std::size_t)std::lround(0.012 * m_rate);
        m_window.resize(m_frame);
        for (std::size_t i = 0; i < m_frame; i++) m_window[i] = (float)(0.5 - 0.5 * std::cos(2 * kPi * (double)i / (double)m_frame));
        m_ola.assign(m_frame * m_channels, 0.f);
        const std::int64_t pad = (std::int64_t)(m_hop + m_seek);
        m_base = -pad;
        m_end = 0;
        m_in.assign((std::size_t)pad * m_channels, 0.f);
        m_pos = -(double)m_hop;
        m_prev = 0;
        m_skip = m_hop;
    } else {
        m_base = -m_taps;
        m_end = 0;
        m_in.assign((std::size_t)m_taps * m_channels, 0.f);
        m_pos = 0;
    }
}

bool SpeedProcessor::idle() const { return m_fed == 0; }

double SpeedProcessor::latency_seconds() const {
    if (!m_rate) return 0;
    const double pending = std::max(0.0, (double)m_end - m_pos);
    return pending / m_settings.rate / m_rate;
}

float SpeedProcessor::at(std::int64_t frame, unsigned ch) const {
    if (frame < m_base || frame >= m_end) return 0;
    return m_in[(std::size_t)(frame - m_base) * m_channels + ch];
}

void SpeedProcessor::trim(std::int64_t keepFrom) {
    if (keepFrom <= m_base) return;
    keepFrom = std::min(keepFrom, m_end);
    m_in.erase(m_in.begin(), m_in.begin() + (std::ptrdiff_t)((keepFrom - m_base) * m_channels));
    m_base = keepFrom;
}

void SpeedProcessor::process(const float* in, std::size_t frames, std::vector<float>& out) {
    if (!m_channels || !frames) return;
    m_in.insert(m_in.end(), in, in + frames * m_channels);
    m_end += (std::int64_t)frames;
    m_fed += (std::int64_t)frames;
    const std::size_t start = out.size();
    if (m_settings.keepPitch) stretch(out);
    else resample(out);
    std::size_t made = (out.size() - start) / m_channels;
    if (m_skip) {
        const std::size_t drop = std::min(m_skip, made);
        out.erase(out.begin() + (std::ptrdiff_t)start, out.begin() + (std::ptrdiff_t)(start + drop * m_channels));
        m_skip -= drop;
        made -= drop;
    }
    m_made += (std::int64_t)made;
}

void SpeedProcessor::resample(std::vector<float>& out) {
    const double step = m_settings.rate, c = m_cutoff;
    std::vector<float> weights((std::size_t)m_taps * 2);
    std::array<double, 32> acc{};
    while ((std::int64_t)std::floor(m_pos) + m_taps < m_end) {
        const std::int64_t i0 = (std::int64_t)std::floor(m_pos);
        const double frac = m_pos - (double)i0;
        double sum = 0;
        for (int k = -m_taps + 1; k <= m_taps; k++) {
            const float w = kernel(c * ((double)k - frac));
            weights[(std::size_t)(k + m_taps - 1)] = w;
            sum += w;
        }
        const double norm = sum != 0 ? 1 / sum : 0;
        const unsigned chs = std::min<unsigned>(m_channels, (unsigned)acc.size());
        for (unsigned ch = 0; ch < chs; ch++) acc[ch] = 0;
        for (int k = -m_taps + 1; k <= m_taps; k++) {
            const std::int64_t f = i0 + k;
            if (f < m_base || f >= m_end) continue;
            const float* frame = &m_in[(std::size_t)(f - m_base) * m_channels];
            const double w = weights[(std::size_t)(k + m_taps - 1)];
            for (unsigned ch = 0; ch < chs; ch++) acc[ch] += w * frame[ch];
        }
        for (unsigned ch = 0; ch < m_channels; ch++) out.push_back(ch < chs ? (float)(acc[ch] * norm) : 0.f);
        m_pos += step;
    }
    trim((std::int64_t)std::floor(m_pos) - m_taps);
}

void SpeedProcessor::stretch(std::vector<float>& out) {
    const std::int64_t n = (std::int64_t)m_frame, hop = (std::int64_t)m_hop, seek = (std::int64_t)m_seek;
    auto mono = [this](std::int64_t f) {
        float s = 0;
        for (unsigned ch = 0; ch < m_channels; ch++) s += at(f, ch);
        return s;
    };
    auto score = [&](std::int64_t cand, std::int64_t target, std::int64_t stride) {
        double xy = 0, yy = 0;
        for (std::int64_t i = 0; i < hop; i += stride) {
            const double x = mono(target + i), y = mono(cand + i);
            xy += x * y;
            yy += y * y;
        }
        return yy > 1e-12 ? xy / std::sqrt(yy) : 0.0;
    };
    while (std::llround(m_pos) + seek + n <= m_end) {
        const std::int64_t nominal = std::llround(m_pos);
        std::int64_t chosen = nominal;
        if (!m_first) {
            const std::int64_t target = m_prev + hop;
            const std::int64_t lo = std::max(nominal - seek, m_base), hi = nominal + seek;
            double best = -1e300;
            for (std::int64_t cand = lo; cand <= hi; cand += 4) {
                const double s = score(cand, target, 4);
                if (s > best) best = s, chosen = cand;
            }
            const std::int64_t coarse = chosen;
            best = -1e300;
            for (std::int64_t cand = std::max(coarse - 3, lo); cand <= std::min(coarse + 3, hi); cand++) {
                const double s = score(cand, target, 1);
                if (s > best) best = s, chosen = cand;
            }
        }
        for (std::int64_t i = 0; i < n; i++) {
            const float w = m_window[(std::size_t)i];
            float* o = &m_ola[(std::size_t)i * m_channels];
            for (unsigned ch = 0; ch < m_channels; ch++) o[ch] += w * at(chosen + i, ch);
        }
        out.insert(out.end(), m_ola.begin(), m_ola.begin() + (std::ptrdiff_t)(hop * m_channels));
        std::copy(m_ola.begin() + (std::ptrdiff_t)(hop * m_channels), m_ola.end(), m_ola.begin());
        std::fill(m_ola.end() - (std::ptrdiff_t)(hop * m_channels), m_ola.end(), 0.f);
        m_prev = chosen;
        m_first = false;
        m_pos += (double)hop * m_settings.rate;
        trim(std::min<std::int64_t>(m_prev + hop, std::llround(m_pos) - seek));
    }
}

void SpeedProcessor::drain(std::vector<float>& out) {
    if (!m_channels || idle()) {
        reset();
        return;
    }
    const std::int64_t total = (std::int64_t)std::llround((double)m_fed / m_settings.rate);
    const std::size_t want = (std::size_t)std::max<std::int64_t>(0, total - m_made);
    const std::size_t pad = m_settings.keepPitch ? m_frame + m_seek + 3 * m_hop : (std::size_t)m_taps + 2;
    const std::size_t start = out.size();
    std::vector<float> zeros((std::size_t)(pad + std::ceil(m_settings.rate)) * m_channels, 0.f);
    const std::int64_t fed = m_fed;
    process(zeros.data(), zeros.size() / m_channels, out);
    m_fed = fed;
    if (out.size() - start > want * m_channels) out.resize(start + want * m_channels);
    reset();
}

}
