// Software mixer: every ADXT handle and movie owns a Voice; swv_cri_audio_pull mixes them.
#include <math.h>
#include <string.h>

#include <algorithm>

#include "cri_internal.h"

namespace swvcri {

Voice::Voice(int channels, int rate, int capacity_frames) : nch_(channels), rate_(rate) {
    cap_ = capacity_frames > 0 ? capacity_frames : 1;
    ring_.resize((size_t)cap_ * nch_);
    update_gains_locked();
}

int Voice::free_frames() {
    std::lock_guard<std::mutex> lk(m_);
    return cap_ - count_;
}

int Voice::queued_frames() {
    std::lock_guard<std::mutex> lk(m_);
    return count_;
}

void Voice::push(const int16_t* pcm, int frames) {
    std::lock_guard<std::mutex> lk(m_);
    if (frames > cap_ - count_) frames = cap_ - count_;
    int wr = (rd_ + count_) % cap_;
    for (int i = 0; i < frames; i++) {
        memcpy(&ring_[(size_t)wr * nch_], pcm + (size_t)i * nch_, sizeof(int16_t) * nch_);
        if (++wr == cap_) wr = 0;
    }
    count_ += frames;
}

void Voice::set_eos(bool e) {
    std::lock_guard<std::mutex> lk(m_);
    eos_ = e;
}

void Voice::clear() {
    std::lock_guard<std::mutex> lk(m_);
    rd_ = count_ = 0;
    eos_ = false;
    frac_ = 0;
    prev_[0] = prev_[1] = 0;
    pprev_[0] = pprev_[1] = 0;
    consumed_ = 0;
}

void Voice::update_gains_locked() {
    float g = vol_ <= -960 ? 0.0f : powf(10.0f, (float)vol_ / 200.0f);
    for (int c = 0; c < 2; c++) {
        int p = pan_[c];
        float l, r;
        if (p == -128) {
            if (nch_ == 1) l = r = 0.70710678f;
            else if (c == 0) l = 1, r = 0;
            else l = 0, r = 1;
        } else {
            if (p < -15) p = -15;
            if (p > 15) p = 15;
            float a = (float)(p + 15) / 30.0f * 1.5707963f;
            l = cosf(a);
            r = sinf(a);
        }
        gain_[c][0] = l * g;
        gain_[c][1] = r * g;
    }
}

void Voice::set_volume_db10(int v) {
    std::lock_guard<std::mutex> lk(m_);
    vol_ = v > 0 ? 0 : v;
    update_gains_locked();
}

void Voice::set_pan(int ch, int pan) {
    if (ch < 0 || ch > 1) return;
    std::lock_guard<std::mutex> lk(m_);
    pan_[ch] = pan;
    update_gains_locked();
}

void Voice::set_paused(bool p) {
    std::lock_guard<std::mutex> lk(m_);
    paused_ = p;
}

bool Voice::paused() {
    std::lock_guard<std::mutex> lk(m_);
    return paused_;
}

void Voice::set_active(bool a) {
    std::lock_guard<std::mutex> lk(m_);
    active_ = a;
}

bool Voice::drained() {
    std::lock_guard<std::mutex> lk(m_);
    return eos_ && count_ == 0;
}

int64_t Voice::consumed_frames() {
    std::lock_guard<std::mutex> lk(m_);
    return consumed_;
}

void Voice::set_category(int c) {
    std::lock_guard<std::mutex> lk(m_);
    category_ = c >= 0 && c < SWV_CRI_CAT_COUNT ? c : 0;
}

int Voice::category() {
    std::lock_guard<std::mutex> lk(m_);
    return category_;
}

void Voice::mix_into(float* out, int frames, int out_rate, const float* catgain) {
    std::lock_guard<std::mutex> lk(m_);
    if (!active_ || paused_) return;
    const double step = (double)rate_ / (double)out_rate;
    for (int i = 0; i < frames; i++) {
        if (count_ == 0) break;  // underrun (or end): output nothing for the rest of this call
        // 4-point cubic Hermite between prev_ and the next frame (pprev_ before, the one after next if queued)
        const int16_t* nx = &ring_[(size_t)rd_ * nch_];
        const int16_t* nn = count_ > 1 ? &ring_[(size_t)((rd_ + 1) % cap_) * nch_] : nx;
        const float t = (float)frac_;
        for (int c = 0; c < nch_; c++) {
            float y0 = pprev_[c], y1 = prev_[c], y2 = nx[c], y3 = nn[c];
            float c1 = 0.5f * (y2 - y0);
            float c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
            float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
            float s = ((c3 * t + c2) * t + c1) * t + y1;
            if (catgain) s *= catgain[i];
            out[i * 2 + 0] += s * gain_[c][0];
            out[i * 2 + 1] += s * gain_[c][1];
        }
        frac_ += step;
        while (frac_ >= 1.0 && count_ > 0) {
            const int16_t* f = &ring_[(size_t)rd_ * nch_];
            for (int c = 0; c < nch_; c++) {
                pprev_[c] = prev_[c];
                prev_[c] = f[c];
            }
            if (++rd_ == cap_) rd_ = 0;
            count_--;
            consumed_++;
            frac_ -= 1.0;
        }
        if (frac_ >= 1.0) frac_ = 0.999;  // starved mid-step
    }
}

// ------------------------------------------------------------------------------- global mixer
static std::mutex g_mix_m;
static std::vector<std::shared_ptr<Voice>> g_voices;
static std::vector<float> g_acc;
static int g_rate = 48000;
static float g_master = 1.0f;
// Host volumes per category (swv_cri_audio_set_category_gain): the target and the value reached so far. A change
// is ramped linearly over 20 ms of output so that it cannot click. While a category sits at exactly 1.0 its
// voices are mixed without the extra factor, i.e. as before this setting existed.
static float g_cat_target[SWV_CRI_CAT_COUNT] = {1.0f, 1.0f, 1.0f, 1.0f};
static float g_cat_cur[SWV_CRI_CAT_COUNT] = {1.0f, 1.0f, 1.0f, 1.0f};
static std::vector<float> g_cat_ramp[SWV_CRI_CAT_COUNT];
static std::mutex g_pull_m;  // guards g_last_pull (std::atomic<double> needs libatomic on i686)
static double g_last_pull = -1.0;
static double last_pull() {
    std::lock_guard<std::mutex> lk(g_pull_m);
    return g_last_pull;
}

void mixer_add(const std::shared_ptr<Voice>& v) {
    std::lock_guard<std::mutex> lk(g_mix_m);
    for (auto& x : g_voices)
        if (x == v) return;
    g_voices.push_back(v);
}

void mixer_remove(Voice* v) {
    std::lock_guard<std::mutex> lk(g_mix_m);
    g_voices.erase(std::remove_if(g_voices.begin(), g_voices.end(),
                                  [v](const std::shared_ptr<Voice>& x) { return x.get() == v; }),
                   g_voices.end());
}

bool mixer_is_live() {
    double t = last_pull();
    return t >= 0 && now_seconds() - t < 0.25;
}

static void mix_internal(int16_t* out, int frames);
static double g_last_drain = -1.0;

// Without an audio backend (no pull for 0.25 s) voices are consumed in real time anyway, so that playback
// state (ADXT_STAT_PLAYEND, movie clocks) behaves as if audio were playing. Called from the server.
void mixer_idle_drain() {
    double now = now_seconds();
    if (mixer_is_live()) {
        g_last_drain = now;
        return;
    }
    if (g_last_drain < 0 || now - g_last_drain > 0.5) g_last_drain = now;
    int frames = (int)((now - g_last_drain) * swv_cri_audio_get_rate());
    if (frames < 256) return;
    static std::vector<int16_t> scratch;
    scratch.resize((size_t)frames * 2);
    mix_internal(scratch.data(), frames);
    g_last_drain += (double)frames / swv_cri_audio_get_rate();
}

}  // namespace swvcri

using namespace swvcri;

void swvcri::mix_internal(int16_t* out, int frames) {
    {
        std::lock_guard<std::mutex> lk(g_mix_m);
        g_acc.assign((size_t)frames * 2, 0.0f);
        const float* ramp[SWV_CRI_CAT_COUNT];
        const float step = 1.0f / (0.02f * (float)g_rate);
        for (int c = 0; c < SWV_CRI_CAT_COUNT; c++) {
            if (g_cat_cur[c] == 1.0f && g_cat_target[c] == 1.0f) {
                ramp[c] = nullptr;
                continue;
            }
            g_cat_ramp[c].resize((size_t)frames);
            float cur = g_cat_cur[c];
            const float tgt = g_cat_target[c];
            for (int i = 0; i < frames; i++) {
                if (cur < tgt) cur = cur + step > tgt ? tgt : cur + step;
                else if (cur > tgt) cur = cur - step < tgt ? tgt : cur - step;
                g_cat_ramp[c][(size_t)i] = cur;
            }
            g_cat_cur[c] = cur;
            ramp[c] = g_cat_ramp[c].data();
        }
        for (auto& v : g_voices) v->mix_into(g_acc.data(), frames, g_rate, ramp[v->category()]);
        for (int i = 0; i < frames * 2; i++) {
            float s = g_acc[(size_t)i] * g_master;
            if (s > 32767.f) s = 32767.f;
            if (s < -32768.f) s = -32768.f;
            out[i] = (int16_t)lrintf(s);
        }
    }
}


extern "C" {

void swv_cri_audio_set_rate(int hz) {
    std::lock_guard<std::mutex> lk(g_mix_m);
    if (hz >= 8000 && hz <= 192000) g_rate = hz;
}

int swv_cri_audio_get_rate(void) {
    std::lock_guard<std::mutex> lk(g_mix_m);
    return g_rate;
}

void swv_cri_audio_set_master_gain(float gain) {
    std::lock_guard<std::mutex> lk(g_mix_m);
    g_master = gain < 0 ? 0 : gain;
}

void swv_cri_audio_set_category_gain(int category, float gain) {
    if (category < 0 || category >= SWV_CRI_CAT_COUNT) return;
    std::lock_guard<std::mutex> lk(g_mix_m);
    g_cat_target[category] = gain < 0 ? 0 : (gain > 4.0f ? 4.0f : gain);
}

int swv_cri_audio_pull(int16_t* out, int frames) {
    if (!out || frames <= 0) return 0;
    mix_internal(out, frames);
    {
        double now = now_seconds();
        std::lock_guard<std::mutex> lk(g_pull_m);
        g_last_pull = now;
    }
    server_wake();  // consumption frees ring space: let the server refill promptly
    return frames;
}

}  // extern "C"
