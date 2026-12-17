#include "web/host.h"
#include "core/panel.h"
#include "core/log.h"
#include "core/waveform.h"
#include "mcp/mcp.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>
#include <cstdlib>

namespace jsp::web {

namespace {

struct Decoded {
    std::vector<std::vector<float>> planes;
    unsigned sampleRate = 0, channels = 0;
    size_t frames = 0;
    bool truncated = false;
};

metadb_handle_ptr track_for(const std::string& path, long long cueIndex) {
    t_uint32 sub = 0;
    const std::string fp = fb2k_path(path, &sub);
    if (fp.empty()) return nullptr;
    if (cueIndex >= 0) sub = (t_uint32)cueIndex;
    return metadb::get()->handle_create(fp.c_str(), sub);
}

input_decoder::ptr open_decoder(const metadb_handle_ptr& h, abort_callback& abort) {
    input_decoder::ptr dec;
    try {
        input_entry::g_open_for_decoding(dec, nullptr, h->get_path(), abort);
        dec->initialize(h->get_subsong_index(), input_flag_simpledecode, abort);
    } catch (const exception_aborted&) {
        throw;
    } catch (const std::exception& e) {
        fail("DECODER_FAILED", e.what());
    }
    return dec;
}

void decode(const metadb_handle_ptr& h, double start, double end, bool mono, Decoded& out, abort_callback& abort, size_t maxFrames) {
    input_decoder::ptr dec = open_decoder(h, abort);
    if (start > 0) {
        if (!dec->can_seek()) fail("DECODE_FAILED", "the track cannot seek");
        dec->seek(start, abort);
    }
    audio_chunk_impl chunk;
    size_t want = 0;
    try {
        while (dec->run(chunk, abort)) {
            const unsigned sr = chunk.get_sample_rate(), ch = chunk.get_channel_count();
            if (!out.sampleRate) {
                out.sampleRate = sr;
                out.channels = mono ? 1 : ch;
                out.planes.assign(out.channels, {});
                if (end > start) want = (size_t)std::ceil((end - start) * sr);
            } else if (sr != out.sampleRate || (!mono && ch != out.channels)) {
                out.truncated = true;
                break;
            }
            size_t n = chunk.get_sample_count();
            if (want && out.frames + n > want) n = want - out.frames;
            const audio_sample* d = chunk.get_data();
            for (unsigned c = 0; c < out.channels; c++) out.planes[c].reserve(out.planes[c].size() + n);
            for (size_t i = 0; i < n; i++) {
                if (mono) {
                    float s = 0;
                    for (unsigned c = 0; c < ch; c++) s += (float)d[i * ch + c];
                    out.planes[0].push_back(s / ch);
                } else {
                    for (unsigned c = 0; c < ch; c++) out.planes[c].push_back((float)d[i * ch + c]);
                }
            }
            out.frames += n;
            if (want && out.frames >= want) break;
            if (maxFrames && out.frames >= maxFrames) {
                out.truncated = true;
                break;
            }
        }
    } catch (const exception_aborted&) {
        throw;
    } catch (const Error&) {
        throw;
    } catch (const std::exception& e) {
        fail("DECODE_FAILED", e.what());
    }
}

std::mutex g_pcmLock;
std::map<std::string, std::shared_ptr<abort_callback_impl>> g_pcmTasks;
int g_taskSeq = 0;

using WaveDone = std::function<void(const CachedWaveform* wave, const std::string& code, const std::string& message)>;

struct WaveJob {
    abort_callback_impl abort;
    std::string track;
    std::chrono::steady_clock::time_point started = std::chrono::steady_clock::now();
    bool counted = true;
    std::vector<std::pair<std::string, WaveDone>> waiters;
};

std::mutex g_waveLock;
std::map<std::string, std::shared_ptr<WaveJob>> g_waveJobs;
std::map<std::string, std::string> g_waveLatest;
int g_waveRunning = 0;

void finish_wave(const std::string& key, const std::shared_ptr<WaveJob>& job, const CachedWaveform* wave, std::string code,
                 const std::string& message) {
    std::vector<std::pair<std::string, WaveDone>> waiters;
    int running = 0;
    if (!wave && job->abort.is_aborting()) code = "ABORTED";
    {
        std::lock_guard<std::mutex> lock(g_waveLock);
        if (job->counted) {
            job->counted = false;
            g_waveRunning--;
        }
        running = g_waveRunning;
        waiters.swap(job->waiters);
        auto it = g_waveJobs.find(key);
        if (it != g_waveJobs.end() && it->second == job) g_waveJobs.erase(it);
    }
    const long long ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - job->started).count();
    log::info("web", "waveform " + (wave ? std::string("decoded") : code) + " in " + std::to_string(ms) + " ms, " + std::to_string(running) +
                         " decoding: " + job->track);
    for (auto& w : waiters) w.second(wave, code, message);
}

void waveform_job(const metadb_handle_ptr& h, int points, const std::string& key, const std::string& window, WaveDone done) {
    std::vector<WaveDone> superseded;
    std::shared_ptr<WaveJob> job;
    bool start = false;
    {
        std::lock_guard<std::mutex> lock(g_waveLock);
        const std::string previous = g_waveLatest[window];
        g_waveLatest[window] = key;
        auto old = previous == key ? g_waveJobs.end() : g_waveJobs.find(previous);
        if (old != g_waveJobs.end()) {
            auto& ws = old->second->waiters;
            for (auto it = ws.begin(); it != ws.end();) {
                if (it->first == window) {
                    superseded.push_back(std::move(it->second));
                    it = ws.erase(it);
                } else {
                    ++it;
                }
            }
            if (ws.empty()) {
                old->second->abort.abort();
                if (old->second->counted) {
                    old->second->counted = false;
                    g_waveRunning--;
                }
                log::info("web", "waveform aborted: " + old->second->track);
                g_waveJobs.erase(old);
            }
        }
        auto& slot = g_waveJobs[key];
        if (!slot) {
            slot = std::make_shared<WaveJob>();
            slot->track = h->get_path();
            start = true;
            g_waveRunning++;
            log::info("web", "waveform decoding, " + std::to_string(g_waveRunning) + " at once: " + slot->track);
        }
        slot->waiters.emplace_back(window, std::move(done));
        job = slot;
    }
    for (auto& s : superseded) s(nullptr, "ABORTED", "another track's waveform was asked for");
    if (!start) return;
    const double length = h->get_length();
    std::thread([h, points, length, key, job] {
        try {
            WaveformBuilder builder(points, length);
            input_decoder::ptr dec = open_decoder(h, job->abort);
            audio_chunk_impl chunk;
            std::vector<float> samples;
            size_t frames = 0;
            unsigned rate = 0, chans = 0;
            while (dec->run(chunk, job->abort)) {
                const audio_sample* d = chunk.get_data();
                samples.assign(d, d + chunk.get_used_size());
                builder.add(samples.data(), chunk.get_sample_count(), chunk.get_channels(), chunk.get_sample_rate());
                frames += chunk.get_sample_count();
                rate = chunk.get_sample_rate();
                chans = chunk.get_channels();
            }
            const CachedWaveform w{ builder.finish(), rate ? (double)frames / rate : length, rate, chans };
            jsp::waveform_cache().put(key, w);
            finish_wave(key, job, &w, {}, {});
        } catch (const exception_aborted&) {
            finish_wave(key, job, nullptr, "ABORTED", "aborted");
        } catch (const Error& e) {
            finish_wave(key, job, nullptr, e.code, e.message);
        } catch (const std::exception& e) {
            finish_wave(key, job, nullptr, "DECODE_FAILED", e.what());
        }
    }).detach();
}


struct SpectrumSub {
    std::string window, event;
    int fft = 2048, bands = 64, fps = 30;
    bool db = false, bins = false, stereo = false;
    double minF = 20, maxF = 0, last = 0;
};
std::map<std::string, SpectrumSub> g_specs;
struct PcmStream {
    std::string tag;
    double seconds = 1, last = -1;
    long long session = 0;
};
std::map<std::string, PcmStream> g_streams;
long long g_streamSession = 0;
visualisation_stream::ptr g_vis;
fb2k::objRef g_specTimer;

std::string play_state() {
    auto pc = playback_control::get();
    if (!pc->is_playing()) return "stopped";
    return pc->is_paused() ? "paused" : "playing";
}

Json bands_from(const audio_chunk& sp, const SpectrumSub& s, unsigned sr, double maxF) {
    const unsigned ch = sp.get_channel_count();
    const size_t bins = sp.get_sample_count();
    const audio_sample* d = sp.get_data();
    Json out = Json::array();
    const double lo = std::max(1.0, s.minF), hi = std::max(lo + 1, maxF);
    for (int b = 0; b < s.bands; b++) {
        const double f0 = lo * std::pow(hi / lo, (double)b / s.bands), f1 = lo * std::pow(hi / lo, (double)(b + 1) / s.bands);
        const size_t i0 = (size_t)std::floor(f0 * s.fft / sr), i1 = std::max(i0 + 1, (size_t)std::ceil(f1 * s.fft / sr));
        double sum = 0;
        size_t n = 0;
        for (size_t i = i0; i < i1 && i < bins; i++, n++)
            for (unsigned c = 0; c < ch; c++) sum += std::fabs(d[i * ch + c]) / ch;
        const double avg = n ? sum / n : 0;
        const double db = avg > 0 ? 20 * std::log10(avg) : -160;
        out.push(s.db ? std::max(-160.0, db) : std::clamp((db + 60) / 54, 0.0, 1.0));
    }
    return out;
}

double to_db(double v) { return v > 0 ? std::max(-160.0, 20 * std::log10(v)) : -160.0; }

void stream_tick(double t, bool playing) {
    for (auto& [window, st] : g_streams) {
        if (!playing) {
            st.last = -1;
            continue;
        }
        const double from = st.last < 0 || t < st.last || t - st.last > st.seconds ? t - std::min(st.seconds, 0.2) : st.last;
        st.last = t;
        audio_chunk_impl chunk;
        if (t <= from || !g_vis->get_chunk_absolute(chunk, from, t - from) || !chunk.get_sample_count()) continue;
        const audio_sample* d = chunk.get_data();
        const std::vector<float> pcm(d, d + chunk.get_sample_count() * chunk.get_channel_count());
        emit_to(window, "__gfstream", Json::object()
                                          .set("tag", st.tag)
                                          .set("session", st.session)
                                          .set("seconds", st.seconds)
                                          .set("channels", (long long)chunk.get_channel_count())
                                          .set("sampleRate", (long long)chunk.get_sample_rate())
                                          .set("data", pui::mcp::base64({ (const char*)pcm.data(), pcm.size() * sizeof(float) })));
    }
}

void spectrum_tick() {
    if (g_specs.empty() && g_streams.empty()) return;
    if (!g_vis.is_valid()) visualisation_manager::get()->create_stream(g_vis, visualisation_manager::KStreamFlagNewFFT);
    if (!g_vis.is_valid()) return;
    if (!g_streams.empty()) {
        double t = 0;
        auto pc = playback_control::get();
        const bool playing = g_vis->get_absolute_time(t) && pc->is_playing() && !pc->is_paused();
        stream_tick(t, playing);
    }
    const double now = now_ms();
    const std::string state = play_state();
    double t = 0;
    const bool haveTime = g_vis->get_absolute_time(t);
    std::map<int, audio_chunk_impl> spectra;
    for (auto& [id, s] : g_specs) {
        if (now - s.last < 1000.0 / s.fps - 2) continue;
        s.last = now;
        audio_chunk_impl& sp = spectra[s.fft];
        if (!sp.get_sample_count() && (!haveTime || state != "playing" || !g_vis->get_spectrum_absolute(sp, t, s.fft))) g_vis->make_fake_spectrum_absolute(sp, t, s.fft);
        const unsigned sr = sp.get_sample_rate() ? sp.get_sample_rate() : 44100;
        const double maxF = s.maxF > 0 ? std::min(s.maxF, sr / 2.0) : sr / 2.0;
        Json frame = Json::object()
                         .set("subscriptionId", id)
                         .set("output", s.bins ? "bins" : "bands")
                         .set("fftSize", s.fft)
                         .set("scale", s.db || s.bins ? "db" : "weighted")
                         .set("sampleRate", (long long)sr)
                         .set("minFrequency", s.minF)
                         .set("maxFrequency", maxF)
                         .set("state", state)
                         .set("streamTime", t)
                         .set("hostTime", now);
        if (s.bins) {
            const unsigned ch = sp.get_channel_count();
            const size_t first = (size_t)std::ceil(s.minF * s.fft / sr), last = std::min(sp.get_sample_count(), (size_t)std::floor(maxF * s.fft / sr) + 1);
            Json mix = Json::array(), l = Json::array(), r = Json::array();
            const audio_sample* d = sp.get_data();
            for (size_t i = first; i < last; i++) {
                if (s.stereo) {
                    l.push(to_db(std::fabs(d[i * ch])));
                    r.push(to_db(std::fabs(d[i * ch + (ch > 1 ? 1 : 0)])));
                } else {
                    double m = 0;
                    for (unsigned c = 0; c < ch; c++) m += std::fabs(d[i * ch + c]);
                    mix.push(to_db(m / std::max(1u, ch)));
                }
            }
            frame.set("firstBin", num(first)).set("channels", s.stereo ? "stereo" : "mix").set("channelCount", (long long)ch);
            if (s.stereo) frame.set("left", l).set("right", r);
            else frame.set("spectrum", mix);
        } else {
            frame.set("spectrum", bands_from(sp, s, sr, maxF)).set("bands", s.bands);
        }
        emit_to(s.window, s.event, frame);
    }
}

void update_timer() {
    int fps = 0;
    for (auto& [id, s] : g_specs) fps = std::max(fps, s.fps);
    if (!g_streams.empty()) fps = 60;
    g_specTimer.release();
    if (!fps) {
        g_vis.release();
        return;
    }
    g_specTimer = fb2k::registerTimer(1.0 / fps, [] { spectrum_tick(); });
}

Json wave_result(const Json& base, const CachedWaveform& raw, const std::string& method, bool db, bool isSigned, bool cached, const std::string& taskId) {
    const std::vector<float>& src = isSigned ? raw.wave.extremes : method == "rms" ? raw.wave.rms : raw.wave.peaks;
    double maxAmp = 0;
    Json r = base;
    r.set("waveform", waveform_points(src, isSigned, db, maxAmp))
        .set("maxAmplitude", maxAmp)
        .set("duration", num(raw.duration))
        .set("sampleRate", (long long)raw.sampleRate)
        .set("channels", (long long)raw.channels)
        .set("cached", cached);
    if (!taskId.empty()) r.set("taskId", taskId);
    return r;
}

std::string pcm_buffer(const Decoded& d, unsigned rate) {
    const size_t frames = d.planes.empty() ? 0 : d.planes[0].size();
    std::string buf(64 + frames * 4 * d.channels, '\0');
    const uint32_t hdr[16] = { 0x4d435047, 1, d.channels, rate, (uint32_t)frames, 0, (uint32_t)frames, 0 };
    std::memcpy(buf.data(), hdr, 64);
    for (unsigned ch = 0; ch < d.channels; ch++) std::memcpy(buf.data() + 64 + (size_t)ch * frames * 4, d.planes[ch].data(), frames * 4);
    return buf;
}

}

void audio_stop() {
    g_specs.clear();
    g_streams.clear();
    update_timer();
    std::lock_guard<std::mutex> lock(g_pcmLock);
    for (auto& [id, abort] : g_pcmTasks) abort->abort();
}

JSP_WEB_API(register_audio) {
    def("audio.subscribeSpectrum", [](const Call& c) {
        int fft = (int)c.integer("fftSize", 2048);
        if (fft < 64 || fft > 65536 || (fft & (fft - 1))) fail("INVALID_PARAMS", "fftSize must be a power of two");
        const std::string output = c.str("output", "bands");
        const bool bins = output == "bins";
        const std::string scale = c.str("scale", bins ? "db" : "weighted");
        if (bins && scale != "db") fail("INVALID_PARAMS", "bin output is always db");
        const std::string chans = c.str("channels", "mix");
        if (!bins && chans == "stereo") fail("INVALID_PARAMS", "stereo needs bin output");
        const int bands = (int)std::clamp(c.integer("bands", 64), 8LL, (long long)fft / 2);
        if (!bins && bands >= 32 && fft < 8192) fft = 8192;
        SpectrumSub s;
        s.window = c.window();
        s.event = c.str("event", "audio:spectrum");
        s.fft = fft;
        s.bands = bands;
        s.fps = (int)std::clamp(c.integer("fps", 30), 1LL, 60LL);
        s.db = scale == "db";
        s.bins = bins;
        s.stereo = chans == "stereo";
        s.minF = c.number("minFrequency", 20);
        s.maxF = c.number("maxFrequency", 0);
        const std::string sid = c.str("subscriptionId", c.window() + ":" + s.event);
        g_specs[sid] = s;
        update_timer();
        return Json::object()
            .set("subscriptionId", sid)
            .set("fftSize", c.integer("fftSize", 2048))
            .set("bands", bands)
            .set("fps", s.fps)
            .set("scale", bins ? "db" : scale)
            .set("backgroundThrottle", c.flag("backgroundThrottle"))
            .set("minFrequency", s.minF)
            .set("maxFrequency", s.maxF > 0 ? Json(s.maxF) : Json())
            .set("output", output)
            .set("channels", chans)
            .set("event", s.event)
            .set("streamReady", true);
    });
    def("audio.unsubscribeSpectrum", [](const Call& c) {
        const std::string sid = c.str("subscriptionId");
        int removed = 0;
        for (auto it = g_specs.begin(); it != g_specs.end();) {
            if (it->second.window == c.window() && (sid.empty() || it->first == sid)) {
                it = g_specs.erase(it);
                removed++;
            } else {
                ++it;
            }
        }
        update_timer();
        return Json::object().set("removed", removed).set("subscriptionId", sid);
    });
    def("audio.subscribeStream", [](const Call&) -> Json { fail("NOT_SUPPORTED", "live PCM streaming is not available"); });
    def("audio.unsubscribeStream", [](const Call&) { return Json::object().set("removed", 0); });
    def("gf/audio.openStream", [](const Call& c) {
        PcmStream& st = g_streams[c.window()];
        st.tag = c.str("tag");
        st.seconds = std::clamp(c.number("seconds", 1), 0.1, 4.0);
        st.last = -1;
        st.session = ++g_streamSession;
        update_timer();
        return Json::object().set("opened", true).set("seconds", st.seconds);
    });
    def("gf/audio.closeStream", [](const Call& c) {
        const bool closed = g_streams.erase(c.window()) > 0;
        update_timer();
        return Json::object().set("closed", closed);
    });

    def_async("audio.generateFullWaveform", [](const Call& c, Reply reply) {
        const std::string path = c.required("path");
        const int res = (int)std::clamp(c.integer("resolution", 1000), 64LL, 4096LL);
        const std::string method = c.str("method", "peak"), scale = c.str("scale", "linear");
        const bool isSigned = c.flag("signed"), db = scale == "db";
        const metadb_handle_ptr h = track_for(path, c.integer("cueIndex", -1));
        if (!h.is_valid()) fail("INVALID_PARAMS", "invalid path");
        const std::string key = jsp::waveform_key(h, res, 0, 0);
        const Json base = Json::object().set("resolution", res).set("method", method).set("scale", scale).set("signed", isSigned).set("path", path);
        CachedWaveform hit;
        if (c.flag("preferCache", true) && jsp::waveform_cache().get(key, hit)) return reply(wave_result(base, hit, method, db, isSigned, true, {}).set("status", "ready"));
        const std::string taskId = "wave_" + std::to_string(++g_taskSeq);
        Json pending = base;
        reply(pending.set("status", "pending").set("cached", false).set("taskId", taskId));
        waveform_job(h, res, key, c.window(), [=](const CachedWaveform* w, const std::string& code, const std::string& message) {
            if (w) {
                const CachedWaveform raw = *w;
                post([=] { emit("audio:fullWaveformReady", wave_result(base, raw, method, db, isSigned, false, taskId)); });
            } else {
                post([=] { emit("audio:fullWaveformFailed", Json::object().set("taskId", taskId).set("path", path).set("error", message).set("code", code)); });
            }
        });
    });

    def("audio.decodePcm", [](const Call& c) {
        const std::string path = c.required("path");
        const metadb_handle_ptr h = track_for(path, c.integer("cueIndex", -1));
        if (!h.is_valid()) fail("INVALID_PARAMS", "invalid path");
        const double start = std::max(0.0, c.number("start", 0)), end = c.number("end", 0);
        if (c.has("end") && end <= start) fail("INVALID_PARAMS", "end must be greater than start");
        const unsigned targetRate = (unsigned)std::max(0LL, c.integer("sampleRate", 0));
        const bool mono = c.flag("mono");
        const std::string taskId = "pcm_" + std::to_string(++g_taskSeq);
        const std::string window = c.window();
        auto abort = std::make_shared<abort_callback_impl>();
        {
            std::lock_guard<std::mutex> lock(g_pcmLock);
            g_pcmTasks[taskId] = abort;
        }
        std::thread([=] {
            auto failed = [&](const std::string& code, const std::string& msg) {
                emit_to(window, "audio:pcmFailed", Json::object().set("taskId", taskId).set("path", path).set("error", msg).set("code", code));
            };
            try {
                Decoded d;
                decode(h, start, end, mono, d, *abort, 60ull * 60 * 192000);
                bool resampled = false;
                unsigned rate = d.sampleRate;
                if (targetRate && targetRate != d.sampleRate && d.sampleRate) {
                    for (auto& p : d.planes) p = resample(p, d.sampleRate, targetRate);
                    rate = targetRate;
                    resampled = true;
                }
                const size_t frames = d.planes.empty() ? 0 : d.planes[0].size();
                put_pcm(taskId, pcm_buffer(d, rate));
                const double dur = rate ? (double)frames / rate : 0;
                const Json info = Json::object()
                                      .set("purpose", "audio.decodePcm")
                                      .set("taskId", taskId)
                                      .set("path", path)
                                      .set("sampleRate", (long long)rate)
                                      .set("channels", (long long)d.channels)
                                      .set("frames", num(frames));
                emit_to(window, "__sharedbuffer", Json::object().set("url", "/__pcm/" + taskId).set("info", info));
                emit_to(window, "audio:pcmReady", Json::object()
                                                      .set("taskId", taskId)
                                                      .set("path", path)
                                                      .set("sampleRate", (long long)rate)
                                                      .set("channels", (long long)d.channels)
                                                      .set("frames", num(frames))
                                                      .set("start", start)
                                                      .set("end", start + dur)
                                                      .set("duration", dur)
                                                      .set("truncated", d.truncated)
                                                      .set("resampled", resampled));
            } catch (const exception_aborted&) {
                failed("CANCELLED", "cancelled");
            } catch (const Error& e) {
                failed(e.code, e.message);
            } catch (const std::exception& e) {
                failed("UNKNOWN_ERROR", e.what());
            }
            std::lock_guard<std::mutex> lock(g_pcmLock);
            g_pcmTasks.erase(taskId);
        }).detach();
        return Json::object().set("taskId", taskId).set("status", "pending");
    });
    def("audio.cancelDecodePcm", [](const Call& c) {
        std::lock_guard<std::mutex> lock(g_pcmLock);
        auto it = g_pcmTasks.find(c.required("taskId"));
        if (it == g_pcmTasks.end()) return Json::object().set("cancelled", false);
        it->second->abort();
        return Json::object().set("cancelled", true);
    });
}


JSP_WEB_API(register_gf_audio) {
    def_async("gf/audio.waveform", [](const Call& c, Reply reply) {
        const metadb_handle_ptr h = gf_handle(c["track"]);
        if (!h.is_valid()) fail("INVALID_PARAMS", "no track");
        const int points = (int)std::clamp(c.integer("points", 1000), 16LL, 10000LL);
        const std::string key = jsp::waveform_key(h, points, 0, 0);
        const auto peaks_reply = [](const CachedWaveform& w) {
            Json peaks = Json::array();
            for (float v : w.wave.peaks) peaks.push(std::round(v * 10000) / 10000);
            return Json::object().set("peaks", peaks).set("duration", w.duration).set("channels", (long long)w.channels);
        };
        CachedWaveform hit;
        if (jsp::waveform_cache().get(key, hit)) return reply(peaks_reply(hit));
        waveform_job(h, points, key, c.window(), [peaks_reply, reply](const CachedWaveform* w, const std::string& code, const std::string& message) {
            reply(w ? peaks_reply(*w) : error_envelope(code, message));
        });
    });
    def_async("gf/audio.decodePcm", [](const Call& c, Reply reply) {
        const metadb_handle_ptr h = gf_handle(c["track"]);
        if (!h.is_valid()) fail("INVALID_PARAMS", "no track");
        const double start = std::max(0.0, c.number("start")), end = c.number("end");
        const unsigned targetRate = (unsigned)std::max(0LL, c.integer("sampleRate"));
        const bool mono = c.flag("mono");
        const std::string id = c.str("id", "pcm" + std::to_string(++g_taskSeq));
        const std::string window = c.window();
        auto abort = std::make_shared<abort_callback_impl>();
        {
            std::lock_guard<std::mutex> lock(g_pcmLock);
            g_pcmTasks[id] = abort;
        }
        std::thread([=] {
            try {
                Decoded d;
                decode(h, start, end > start ? end : 0, mono, d, *abort, 60ull * 60 * 192000);
                unsigned rate = d.sampleRate;
                if (targetRate && targetRate != d.sampleRate && d.sampleRate) {
                    for (auto& p : d.planes) p = resample(p, d.sampleRate, targetRate);
                    rate = targetRate;
                }
                const size_t frames = d.planes.empty() ? 0 : d.planes[0].size();
                put_pcm(id, pcm_buffer(d, rate));
                emit_to(window, "__gfpcm", Json::object().set("url", "/__pcm/" + id).set("info", Json::object().set("id", id).set("frames", num(frames)).set("channels", (long long)d.channels).set("sampleRate", (long long)rate)));
                reply(Json::object().set("end", start + (rate ? (double)frames / rate : 0)).set("ended", !d.truncated && end <= start).set("frames", num(frames)).set("sampleRate", (long long)rate).set("channels", (long long)d.channels));
            } catch (const exception_aborted&) {
                reply(error_envelope("CANCELLED", "cancelled"));
            } catch (const Error& e) {
                reply(error_envelope(e));
            } catch (const std::exception& e) {
                reply(error_envelope("DECODE_FAILED", e.what()));
            }
            std::lock_guard<std::mutex> lock(g_pcmLock);
            g_pcmTasks.erase(id);
        }).detach();
    });
    def("gf/audio.cancelDecodePcm", [](const Call& c) {
        std::lock_guard<std::mutex> lock(g_pcmLock);
        auto it = g_pcmTasks.find(c.str("id"));
        if (it != g_pcmTasks.end()) it->second->abort();
        return Json::object().set("cancelled", it != g_pcmTasks.end());
    });
}

}
