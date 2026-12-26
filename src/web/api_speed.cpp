#include "web/host.h"
#include "core/log.h"
#include "core/speed.h"

#include <atomic>
#include <cstdint>
#include <mutex>
#include <vector>

namespace jsp::web {

namespace {

constexpr GUID kSpeedDspGuid = { 0x6c1f0f43, 0x3b8e, 0x4f0a, { 0x9d, 0x52, 0x1e, 0x7b, 0xa4, 0x33, 0xc8, 0x05 } };
constexpr GUID kSpeedSettingsGuid = { 0x0d5d4f7e, 0x8a61, 0x4c2b, { 0xb6, 0x1e, 0x52, 0x39, 0x7c, 0xe0, 0x14, 0xa9 } };

cfg_string cfg_speed(kSpeedSettingsGuid, "");

std::mutex g_lock;
SpeedSettings g_speed;
bool g_loaded = false;
std::atomic<std::uint64_t> g_version{ 1 };

SpeedSettings settings() {
    std::lock_guard<std::mutex> lock(g_lock);
    if (!g_loaded) {
        g_loaded = true;
        Json saved;
        if (Json::parse(cfg_speed.get().c_str(), saved)) g_speed = speed_apply(SpeedSettings{}, saved);
    }
    return g_speed;
}

void store(const SpeedSettings& s) {
    {
        std::lock_guard<std::mutex> lock(g_lock);
        g_speed = s;
        g_loaded = true;
    }
    cfg_speed.set(Json::object().set("rate", s.rate).set("keepPitch", s.keepPitch).dump().c_str());
    g_version++;
}

class SpeedDsp : public dsp_impl_base {
public:
    static GUID g_get_guid() { return kSpeedDspGuid; }
    static void g_get_name(pfc::string_base& out) { out = "JS Panel playback speed"; }

    bool on_chunk(audio_chunk* chunk, abort_callback&) override {
        const std::uint64_t version = g_version.load();
        const unsigned rate = chunk->get_sample_rate(), channels = chunk->get_channel_count();
        if (version != m_version || rate != m_rate || channels != m_channels) {
            const SpeedSettings s = settings();
            if (!speed_active(s)) m_proc.drain(m_out);
            else if (s.keepPitch != m_settings.keepPitch || rate != m_rate || channels != m_channels) {
                m_proc.drain(m_out);
                m_proc.configure(s, rate, channels);
            } else m_proc.configure(s, rate, channels);
            if (speed_active(s) && (s.rate != m_settings.rate || s.keepPitch != m_settings.keepPitch || !m_version))
                log::info("web", std::string("playback speed: ") + std::to_string(s.rate).substr(0, 4) + "x, " + (s.keepPitch ? "time-stretch" : "varispeed"));
            m_settings = s;
            m_version = version;
            m_rate = rate;
            m_channels = channels;
            m_config = chunk->get_channel_config();
        }
        const audio_sample* data = chunk->get_data();
        const std::size_t samples = chunk->get_sample_count() * channels;
        if (!speed_active(m_settings)) {
            if (m_out.empty()) return true;
            m_out.insert(m_out.end(), data, data + samples);
        } else {
            m_in.assign(data, data + samples);
            m_proc.process(m_in.data(), chunk->get_sample_count(), m_out);
        }
        if (m_out.empty()) return false;
        put(chunk);
        return true;
    }
    void put(audio_chunk* chunk) {
        m_samples.assign(m_out.begin(), m_out.end());
        chunk->set_data(m_samples.data(), m_out.size() / m_channels, m_channels, m_rate, m_config);
        m_out.clear();
    }
    void on_endofplayback(abort_callback&) override {
        m_proc.drain(m_out);
        if (m_out.empty() || !m_channels) return;
        put(insert_chunk(m_out.size()));
    }
    void on_endoftrack(abort_callback&) override {}
    void flush() override {
        m_proc.reset();
        m_out.clear();
    }
    double get_latency() override { return m_proc.latency_seconds(); }
    bool need_track_change_mark() override { return false; }

private:
    SpeedProcessor m_proc;
    SpeedSettings m_settings;
    std::vector<float> m_in, m_out;
    std::vector<audio_sample> m_samples;
    std::uint64_t m_version = 0;
    unsigned m_rate = 0, m_channels = 0, m_config = 0;
};

dsp_factory_nopreset_t<SpeedDsp> g_speedDspFactory;

bool in_chain() {
    dsp_preset_impl preset;
    return dsp_config_manager::get()->core_query_dsp(kSpeedDspGuid, preset);
}

void ensure_in_chain() {
    if (in_chain()) return;
    dsp_preset_impl preset;
    preset.set_owner(kSpeedDspGuid);
    preset.set_data(nullptr, 0);
    dsp_config_manager::get()->core_enable_dsp(preset, dsp_config_manager::default_insert_last);
    log::info("web", "added JS Panel playback speed to the DSP chain");
}

Json state() {
    const SpeedSettings s = settings();
    if (speed_active(s)) ensure_in_chain();
    return speed_to_json(s).set("inChain", in_chain());
}

}

double playback_rate() {
    const SpeedSettings s = settings();
    return speed_active(s) && in_chain() ? s.rate : 1;
}

JSP_WEB_API(register_speed) {
    def("gf/speed.get", [](const Call&) { return state(); });
    def("gf/speed.set", [](const Call& c) {
        store(speed_apply(settings(), c.params()));
        const Json s = state();
        if (subscribed("speed.changed")) emit("speed.changed", Json::object().set("state", s));
        return s;
    });
}

}
