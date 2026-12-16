#include "waveform.h"
#include "fs_util.h"
#include "js_api_util.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>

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

namespace jsp {

namespace {

constexpr char kMagic[8] = { 'J', 'S', 'P', 'W', 'A', 'V', 'E', '1' };

template <typename T>
void put_raw(std::string& out, T v) {
    out.append(reinterpret_cast<const char*>(&v), sizeof v);
}

template <typename T>
bool get_raw(const std::string& in, std::size_t& at, T& v) {
    if (in.size() - at < sizeof v) return false;
    std::memcpy(&v, in.data() + at, sizeof v);
    at += sizeof v;
    return true;
}

void put_series(std::string& out, const std::vector<float>& v) {
    put_raw<std::uint32_t>(out, (std::uint32_t)v.size());
    out.append(reinterpret_cast<const char*>(v.data()), v.size() * sizeof(float));
}

bool get_series(const std::string& in, std::size_t& at, std::vector<float>& v) {
    std::uint32_t n = 0;
    if (!get_raw(in, at, n) || (in.size() - at) / sizeof(float) < n) return false;
    v.resize(n);
    std::memcpy(v.data(), in.data() + at, n * sizeof(float));
    at += n * sizeof(float);
    return true;
}

}

std::string encode_waveform(const CachedWaveform& w) {
    std::string out(kMagic, sizeof kMagic);
    put_raw(out, w.duration);
    put_raw<std::uint32_t>(out, w.sampleRate);
    put_raw<std::uint32_t>(out, w.channels);
    for (const auto* s : { &w.wave.peaks, &w.wave.rms, &w.wave.extremes, &w.wave.average }) put_series(out, *s);
    return out;
}

bool decode_waveform(const std::string& bytes, CachedWaveform& w) {
    if (bytes.size() < sizeof kMagic || bytes.compare(0, sizeof kMagic, kMagic, sizeof kMagic) != 0) return false;
    std::size_t at = sizeof kMagic;
    CachedWaveform r;
    std::uint32_t rate = 0, channels = 0;
    if (!get_raw(bytes, at, r.duration) || !get_raw(bytes, at, rate) || !get_raw(bytes, at, channels)) return false;
    r.sampleRate = rate;
    r.channels = channels;
    for (auto* s : { &r.wave.peaks, &r.wave.rms, &r.wave.extremes, &r.wave.average })
        if (!get_series(bytes, at, *s)) return false;
    if (at != bytes.size()) return false;
    w = std::move(r);
    return true;
}

WaveformCache::WaveformCache(std::string dir, std::size_t memoryEntries, std::size_t files)
    : m_dir(std::move(dir)), m_memoryEntries(std::max<std::size_t>(1, memoryEntries)), m_files(files) {}

std::string WaveformCache::file_for(const std::string& key) const {
    char name[32];
    std::snprintf(name, sizeof name, "%016llx.wave", fnv1a(key));
    return m_dir.empty() ? std::string() : fs_utf8(fs_path(m_dir) / name);
}

void WaveformCache::remember(const std::string& key, const CachedWaveform& w) {
    auto it = m_index.find(key);
    if (it != m_index.end()) m_recent.erase(it->second);
    m_recent.emplace_front(key, w);
    m_index[key] = m_recent.begin();
    while (m_recent.size() > m_memoryEntries) {
        m_index.erase(m_recent.back().first);
        m_recent.pop_back();
    }
}

bool WaveformCache::get(const std::string& key, CachedWaveform& out) {
    std::lock_guard<std::mutex> lock(m_lock);
    auto it = m_index.find(key);
    if (it != m_index.end()) {
        m_recent.splice(m_recent.begin(), m_recent, it->second);
        out = it->second->second;
        return true;
    }
    const std::string file = file_for(key);
    if (file.empty()) return false;
    const std::string bytes = read_file(file);
    const std::size_t keyAt = bytes.find('\n');
    if (keyAt == std::string::npos || bytes.compare(0, keyAt, key) != 0) return false;
    CachedWaveform w;
    if (!decode_waveform(bytes.substr(keyAt + 1), w)) return false;
    std::error_code ec;
    std::filesystem::last_write_time(fs_path(file), std::filesystem::file_time_type::clock::now(), ec);
    remember(key, w);
    out = std::move(w);
    return true;
}

void WaveformCache::put(const std::string& key, const CachedWaveform& w) {
    std::lock_guard<std::mutex> lock(m_lock);
    remember(key, w);
    const std::string file = file_for(key);
    if (file.empty() || key.find('\n') != std::string::npos) return;
    std::error_code ec;
    std::filesystem::create_directories(fs_path(m_dir), ec);
    const std::string temp = file + ".tmp";
    if (!write_file(temp, key + "\n" + encode_waveform(w))) return;
    std::filesystem::rename(fs_path(temp), fs_path(file), ec);
    if (ec) std::filesystem::remove(fs_path(temp), ec);
    prune();
}

void WaveformCache::prune() {
    std::vector<std::pair<std::filesystem::file_time_type, std::filesystem::path>> found;
    std::error_code ec;
    for (auto it = std::filesystem::directory_iterator(fs_path(m_dir), ec); !ec && it != std::filesystem::directory_iterator(); it.increment(ec)) {
        if (it->path().extension() != ".wave") continue;
        std::error_code e2;
        found.emplace_back(it->last_write_time(e2), it->path());
    }
    if (found.size() <= m_files) return;
    std::sort(found.begin(), found.end());
    for (std::size_t i = 0; i < found.size() - m_files; ++i) std::filesystem::remove(found[i].second, ec);
}

}
