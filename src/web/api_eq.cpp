#include "web/host.h"
#include "core/equalizer.h"
#include "core/log.h"

#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <mutex>

namespace jsp::web {

namespace {

constexpr GUID kEqDspGuid = { 0x247a998d, 0x01a5, 0x4d38, { 0xa4, 0x8c, 0xec, 0x58, 0xeb, 0x34, 0xe7, 0x9a } };
constexpr GUID kEqSettingsGuid = { 0x93fd9452, 0x535d, 0x4776, { 0xb3, 0x7f, 0xcd, 0xb8, 0x37, 0x0a, 0x1a, 0x49 } };

cfg_string cfg_eq(kEqSettingsGuid, "");

std::mutex g_eqLock;
EqSettings g_eq;
bool g_eqLoaded = false;
std::atomic<std::uint64_t> g_eqVersion{ 1 };

EqSettings eq_settings() {
    std::lock_guard<std::mutex> lock(g_eqLock);
    if (!g_eqLoaded) {
        g_eqLoaded = true;
        pui::mcp::Json saved;
        if (pui::mcp::Json::parse(cfg_eq.get().c_str(), saved)) g_eq = eq_apply(EqSettings{}, saved);
    }
    return g_eq;
}

void store_eq(const EqSettings& s) {
    {
        std::lock_guard<std::mutex> lock(g_eqLock);
        g_eq = s;
        g_eqLoaded = true;
    }
    cfg_eq.set(eq_to_json(s).dump().c_str());
    g_eqVersion++;
}

class EqDsp : public dsp_impl_base {
public:
    static GUID g_get_guid() { return kEqDspGuid; }
    static void g_get_name(pfc::string_base& out) { out = "JS Panel equalizer"; }

    bool on_chunk(audio_chunk* chunk, abort_callback&) override {
        const std::uint64_t version = g_eqVersion.load();
        const unsigned rate = chunk->get_sample_rate(), channels = chunk->get_channel_count();
        if (version != m_version || rate != m_rate || channels != m_channels) {
            const EqSettings s = eq_settings();
            m_filter.configure(s, rate, channels);
            if (m_filter.active()) {
                char gain[16];
                std::snprintf(gain, sizeof gain, "%.1f", std::round(eq_output_gain_db(s) * 10) / 10 + 0.0);
                log::info("web", "equalizer: " + s.mode + ", " + std::to_string(eq_bands(s).size()) + " bands, output gain " + gain + " dB, " + std::to_string(rate) + " Hz, " + std::to_string(channels) + " ch");
            }
            m_version = version;
            m_rate = rate;
            m_channels = channels;
        }
        if (m_filter.active()) m_filter.process(chunk->get_data(), chunk->get_sample_count());
        return true;
    }
    void on_endofplayback(abort_callback&) override {}
    void on_endoftrack(abort_callback&) override {}
    void flush() override { m_filter.reset(); }
    double get_latency() override { return 0; }
    bool need_track_change_mark() override { return false; }

private:
    EqFilter m_filter;
    std::uint64_t m_version = 0;
    unsigned m_rate = 0, m_channels = 0;
};

dsp_factory_nopreset_t<EqDsp> g_eqDspFactory;

bool eq_in_chain() {
    dsp_preset_impl preset;
    return dsp_config_manager::get()->core_query_dsp(kEqDspGuid, preset);
}

void ensure_in_chain() {
    if (eq_in_chain()) return;
    dsp_preset_impl preset;
    preset.set_owner(kEqDspGuid);
    preset.set_data(nullptr, 0);
    dsp_config_manager::get()->core_enable_dsp(preset, dsp_config_manager::default_insert_last);
    log::info("web", "added the JS Panel equalizer to the DSP chain");
}

Json eq_state() {
    const EqSettings s = eq_settings();
    if (s.enabled) ensure_in_chain();
    return eq_to_json(s).set("inChain", eq_in_chain()).set("playing", playback_control::get()->is_playing());
}

PowerState g_power;
bool g_powerKnown = false;
fb2k::objRef g_powerTimer;

Json power_json(const PowerState& p) {
    return Json::object().set("onBattery", p.onBattery).set("saver", p.saver).set("percent", p.percent >= 0 ? Json(p.percent) : Json());
}

void watch_power() {
    if (g_powerTimer.is_valid()) return;
    g_powerTimer = fb2k::registerTimer(10.0, [] {
        const PowerState now = power_state();
        if (g_powerKnown && now.onBattery == g_power.onBattery && now.saver == g_power.saver && now.percent == g_power.percent) return;
        g_power = now;
        g_powerKnown = true;
        if (subscribed("system.powerChanged")) emit("system.powerChanged", power_json(now));
    });
}

}

void power_stop() {
    g_powerTimer.release();
    g_powerKnown = false;
}

JSP_WEB_API(register_eq) {
    def("gf/eq.get", [](const Call&) { return eq_state(); });
    def("gf/eq.set", [](const Call& c) {
        store_eq(eq_apply(eq_settings(), c.params()));
        const Json state = eq_state();
        if (subscribed("eq.changed")) emit("eq.changed", Json::object().set("state", state));
        return state;
    });
    def("gf/system.power", [](const Call&) {
        g_power = power_state();
        g_powerKnown = true;
        watch_power();
        return power_json(g_power);
    });
}

}
