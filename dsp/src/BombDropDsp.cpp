// BombDropDsp.cpp: 48 kHz polyphonic WSOLA Drop + -24st continuous Dive Bomb engine.
#include "BombDropDsp.hpp"
#include <resona/math.h>

#if defined(__GNUC__) && !defined(__clang__)
#define ITG_HOT_OPT __attribute__((optimize("O3")))
#else
#define ITG_HOT_OPT
#endif

namespace {

constexpr float kPi = 3.14159265358979323846f;
constexpr float kTwoPi = 6.28318530717958647692f;

inline float absf(float x) { return resona_fabsf(x); }

inline float clampf(float x, float lo, float hi)
{
    return (x < lo) ? lo : ((x > hi) ? hi : x);
}

inline void zero_floats(float *dst, uint32_t n)
{
    for (uint32_t i = 0u; i < n; ++i) dst[i] = 0.0f;
}

inline float step_biquad(float x, const float *c, float &z1, float &z2)
{
    const float y = c[0] * x + z1;
    const float n1 = c[1] * x - c[3] * y + z2;
    const float n2 = c[2] * x - c[4] * y;
    z1 = (absf(n1) < 1e-20f) ? 0.0f : n1;
    z2 = (absf(n2) < 1e-20f) ? 0.0f : n2;
    return y;
}

void calc_butterworth_hpf(float fc_hz, float sr_hz, float c[5])
{
    const float w0 = kTwoPi * fc_hz / sr_hz;
    const float cosw = resona_cosf(w0);
    const float sinw = resona_sinf(w0);
    const float alpha = sinw * 0.70710678f;
    const float inv_a0 = 1.0f / (1.0f + alpha);
    const float half_plus = 0.5f * (1.0f + cosw);

    c[0] = half_plus * inv_a0;
    c[1] = -(1.0f + cosw) * inv_a0;
    c[2] = half_plus * inv_a0;
    c[3] = (-2.0f * cosw) * inv_a0;
    c[4] = (1.0f - alpha) * inv_a0;
}

void calc_highshelf_biquad(float fc_hz, float gain_db, float slope_s, float sr_hz, float c[5])
{
    if (absf(gain_db) < 0.05f) {
        c[0] = 1.0f; c[1] = 0.0f; c[2] = 0.0f; c[3] = 0.0f; c[4] = 0.0f;
        return;
    }
    const float a = resona_exp2f(gain_db * 0.083048202f);
    const float w0 = kTwoPi * fc_hz / sr_hz;
    const float cosw = resona_cosf(w0);
    const float sinw = resona_sinf(w0);
    const float alpha = 0.5f * sinw * resona_sqrtf((a + 1.0f / a) * (1.0f / slope_s - 1.0f) + 2.0f);
    const float ap1 = a + 1.0f;
    const float am1 = a - 1.0f;
    const float two_sqrt_a_alpha = 2.0f * resona_sqrtf(a) * alpha;
    const float a0 = ap1 - am1 * cosw + two_sqrt_a_alpha;
    const float inv_a0 = 1.0f / a0;

    c[0] = a * (ap1 + am1 * cosw + two_sqrt_a_alpha) * inv_a0;
    c[1] = -2.0f * a * (am1 + ap1 * cosw) * inv_a0;
    c[2] = a * (ap1 + am1 * cosw - two_sqrt_a_alpha) * inv_a0;
    c[3] = 2.0f * (am1 - ap1 * cosw) * inv_a0;
    c[4] = (ap1 - am1 * cosw - two_sqrt_a_alpha) * inv_a0;
}

}  // namespace

void BombDropDsp::init_tables()
{
    calc_butterworth_hpf(15.0f, fs, bass_hpf_15);
    bass_lp_coeff = 1.0f - resona_expf(-kTwoPi * 550.0f / fs);

    // CLARITY = 50% fixed voicing matching ITG DROP curve
    const float diff_pct = kFixedClarityPct - 65.0f;
    const float db = clampf(diff_pct * (2.5f / 35.0f), -3.5f, 2.5f);
    calc_highshelf_biquad(2200.0f, db, 0.707f, fs, bass_pres_coeff);

    if (!psram) return;
    for (uint32_t i = 0u; i < kBassFadeLen; ++i) {
        const float u = static_cast<float>(i) / static_cast<float>(kBassFadeLen);
        psram->bass_fade_lut[i] = 0.5f * (1.0f - resona_cosf(kPi * u));
    }
}

void BombDropDsp::reset_wsola()
{
    if (psram) zero_floats(psram->bass_ring, kBassBufSize);
    zero_floats(bass_lp_ring, kBassLpSize);
    bass.wr = 0u;
    bass.lp_wr = 0u;
    bass.lp_cnt = 0u;
    bass.xf_pos = 0u;
    bass.cooldown = 0u;
    bass.silent_cnt = 2400u;
    bass.lp_state = 0.0f;
    bass.lp_acc = 0.0f;
    bass.lag = kBassIdleLag;
    bass.lag2 = kBassIdleLag;
    bass.in_xfade = false;
    bass.warm = false;
    bass.env_fast = 0.0f;
    bass.env_slow = 0.0f;
    bass.hpf_z1 = bass.hpf_z2 = 0.0f;
    bass.pres_z1 = bass.pres_z2 = 0.0f;
}

void BombDropDsp::init(float sample_rate, void *psram_mem, uint32_t psram_bytes)
{
    fs = sample_rate > 1000.0f ? sample_rate : 48000.0f;
    engage_fade_step = 1.0f / (0.004f * fs);  // 4 ms clickless bypass crossfade
    semi_smooth_alpha = 1.0f - resona_expf(-1.0f / (0.005f * fs)); // 5 ms continuous dive smoothing
    psram = (psram_mem && psram_bytes >= kPsramBytes)
                ? static_cast<PsramArena *>(psram_mem)
                : nullptr;

    drop_on = true;
    drop_step = DROP_M3;
    dive_cc = 0.0f;

    init_tables();
    reset();
}

void BombDropDsp::reset()
{
    const float target_semi = (drop_on ? kDropSemitones[drop_step] : 0.0f) - 24.0f * (dive_cc * (1.0f / 127.0f));
    const bool active = drop_on || (dive_cc > 0.5f);
    engage_fade = active ? 1.0f : 0.0f;
    smooth_semi = target_semi;
    reset_wsola();
}

void BombDropDsp::set_param(uint32_t index, float value)
{
    switch (index) {
        case P_DROP_ON:
            drop_on = (value >= 0.5f);
            break;
        case P_DROP_STEP: {
            int32_t s = static_cast<int32_t>(value + (value >= 0.0f ? 0.5f : -0.5f));
            if (s < 0) s = 0;
            if (s >= static_cast<int32_t>(DROP_COUNT)) s = static_cast<int32_t>(DROP_COUNT - 1u);
            drop_step = static_cast<uint32_t>(s);
            break;
        }
        case P_DIVE:
            dive_cc = clampf(value, 0.0f, 127.0f);
            break;
        default:
            break;
    }
}

uint32_t BombDropDsp::find_best_jump(uint32_t pos1_abs, float cur_lag, bool force, bool &corr_ok) const
{
    constexpr uint32_t kWinLp = 96u;
    constexpr uint32_t kTapsLp = 48u;
    const uint32_t min_j_lp = 25u;
    const uint32_t d_int = static_cast<uint32_t>(cur_lag);
    if (cur_lag <= 32.0f) {
        corr_ok = false;
        return 0u;
    }
    uint32_t max_j_48k = static_cast<uint32_t>(cur_lag - 24.0f);
    if (max_j_48k > 1600u) max_j_48k = 1600u;
    const uint32_t max_j_lp = max_j_48k / kBassDecim;
    if (max_j_lp <= min_j_lp + 2u) {
        corr_ok = false;
        return force ? max_j_48k : 0u;
    }

    const uint32_t lag_lp = d_int / kBassDecim;
    const uint32_t p1_lp = (bass.lp_wr + kBassLpSize - (lag_lp & kBassLpMask)) & kBassLpMask;
    const float *lp_ring = bass_lp_ring;
    const float *b_ring = psram->bass_ring;

    float tmpl[kTapsLp];
    float t_en = 0.0f;
    for (uint32_t t = 0u; t < kTapsLp; ++t) {
        const float v = lp_ring[(p1_lp + kBassLpSize - kWinLp + 1u + t * 2u) & kBassLpMask];
        tmpl[t] = v;
        t_en += v * v;
    }
    if (t_en < 1e-8f) {
        corr_ok = true;
        return (cur_lag > kBassIdleLag + 16.0f) ? static_cast<uint32_t>(cur_lag - kBassIdleLag) : 0u;
    }

    uint32_t best_j_lp = min_j_lp;
    float best_num = 0.0f;
    float best_den = 1.0f;
    bool has_any = false;
    bool has_pos = false;
    for (uint32_t j_lp = min_j_lp; j_lp <= max_j_lp; j_lp += 2u) {
        const uint32_t p2_lp = (p1_lp + j_lp) & kBassLpMask;
        float dot = 0.0f;
        float c_en = 1e-9f;
        for (uint32_t t = 0u; t < kTapsLp; ++t) {
            const float v = lp_ring[(p2_lp + kBassLpSize - kWinLp + 1u + t * 2u) & kBassLpMask];
            dot += tmpl[t] * v;
            c_en += v * v;
        }
        if (dot >= 0.0f) {
            const float d2 = dot * dot;
            if (!has_pos || (d2 * best_den > best_num * c_en)) {
                has_pos = true;
                has_any = true;
                best_num = d2;
                best_den = c_en;
                best_j_lp = j_lp;
            }
        } else if (!has_pos) {
            const float d2 = -(dot * dot);
            if (!has_any || (d2 * best_den > best_num * c_en)) {
                has_any = true;
                best_num = d2;
                best_den = c_en;
                best_j_lp = j_lp;
            }
        }
    }
    for (int32_t djl = -1; djl <= 1; djl += 2) {
        const int32_t j_lp = static_cast<int32_t>(best_j_lp) + djl;
        if (j_lp < static_cast<int32_t>(min_j_lp) || j_lp > static_cast<int32_t>(max_j_lp)) continue;
        const uint32_t p2_lp = (p1_lp + static_cast<uint32_t>(j_lp)) & kBassLpMask;
        float dot = 0.0f;
        float c_en = 1e-9f;
        for (uint32_t t = 0u; t < kTapsLp; ++t) {
            const float v = lp_ring[(p2_lp + kBassLpSize - kWinLp + 1u + t * 2u) & kBassLpMask];
            dot += tmpl[t] * v;
            c_en += v * v;
        }
        if (dot >= 0.0f) {
            const float d2 = dot * dot;
            if (!has_pos || (d2 * best_den > best_num * c_en)) {
                has_pos = true;
                best_num = d2;
                best_den = c_en;
                best_j_lp = static_cast<uint32_t>(j_lp);
            }
        }
    }
    if (!force && (!has_pos || (best_num < 0.8649f * t_en * best_den))) {
        corr_ok = false;
        return 0u;
    }

    const int32_t center_j = static_cast<int32_t>(best_j_lp * kBassDecim);
    const int32_t min_j = 180;
    const int32_t max_j = static_cast<int32_t>(max_j_48k);
    int32_t best_j = (center_j < min_j) ? min_j : ((center_j > max_j) ? max_j : center_j);
    float f_num = -1.0f;
    float f_den = 1.0f;
    bool f_pos = false;
    constexpr uint32_t kFineTaps = 32u;
    float fine_tmpl[kFineTaps];
    for (uint32_t t = 0u; t < kFineTaps; ++t) {
        fine_tmpl[t] = b_ring[(pos1_abs + kBassBufSize - 64u + 1u + t * 2u) & kBassBufMask];
    }
    for (int32_t off = -8; off <= 8; ++off) {
        const int32_t j = center_j + off;
        if (j < min_j || j > max_j) continue;
        const uint32_t p2 = pos1_abs + static_cast<uint32_t>(j);
        float dot = 0.0f;
        float c_en = 1e-9f;
        for (uint32_t t = 0u; t < kFineTaps; ++t) {
            const float vc = b_ring[(p2 + kBassBufSize - 64u + 1u + t * 2u) & kBassBufMask];
            dot += fine_tmpl[t] * vc;
            c_en += vc * vc;
        }
        if (dot >= 0.0f) {
            const float d2 = dot * dot;
            if (!f_pos || (d2 * f_den > f_num * c_en)) {
                f_pos = true;
                f_num = d2;
                f_den = c_en;
                best_j = j;
            }
        }
    }

    const uint32_t p2_ver = pos1_abs + static_cast<uint32_t>(best_j);
    float vdot = 0.0f;
    float ven1 = 1e-9f;
    float ven2 = 1e-9f;
    for (uint32_t k = 0u; k < 384u; k += 4u) {
        const float a1 = b_ring[(pos1_abs + kBassBufSize - 384u + 1u + k) & kBassBufMask];
        const float a2 = b_ring[(p2_ver + kBassBufSize - 384u + 1u + k) & kBassBufMask];
        vdot += a1 * a2;
        ven1 += a1 * a1;
        ven2 += a2 * a2;
    }
    corr_ok = (vdot > 0.0f) && ((vdot * vdot) >= (0.81f * ven1 * ven2));
    return static_cast<uint32_t>(best_j);
}

ITG_HOT_OPT void BombDropDsp::process(const float *in, float *out, uint32_t frames)
{
    if (!psram) {
        for (uint32_t i = 0u; i < frames; ++i) out[i] = in[i];
        return;
    }

    const float base_semi = drop_on ? kDropSemitones[drop_step < DROP_COUNT ? drop_step : DROP_M3] : 0.0f;
    const float dive_semi = -24.0f * (dive_cc * (1.0f / 127.0f));
    const float target_semi = base_semi + dive_semi;
    constexpr bool kHoldAttack = (kFixedAttackPct > 10.0f);

    float *b_ring = psram->bass_ring;
    float *lp_ring = bass_lp_ring;
    const float *fade_lut = psram->bass_fade_lut;

    auto read_cubic_lag = [&](float cur_lag) -> float {
        if (cur_lag <= 0.0f) return 0.0f;
        const uint32_t d_int = static_cast<uint32_t>(cur_lag);
        if (!bass.warm && bass.wr <= d_int + 1u) return 0.0f;
        const float d_frac = cur_lag - static_cast<float>(d_int);
        const uint32_t i1 = (bass.wr + kBassBufSize - ((d_int + 1u) & kBassBufMask)) & kBassBufMask;
        const float t = 1.0f - d_frac;
        const float y0 = b_ring[(i1 + kBassBufSize - 1u) & kBassBufMask];
        const float y1 = b_ring[i1];
        const float y2 = b_ring[(i1 + 1u) & kBassBufMask];
        const float y3 = b_ring[(i1 + 2u) & kBassBufMask];
        const float c0 = y1;
        const float c1 = 0.5f * (y2 - y0);
        const float c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
        const float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
        return ((c3 * t + c2) * t + c1) * t + c0;
    };

    for (uint32_t i = 0u; i < frames; ++i) {
        float x = in[i];
        if (!(x == x) || absf(x) > 1e6f) x = 0.0f;

        // 1. Always keep background history, 15 Hz HPF, attack envelope, and 6 kHz LP warm
        // so engaging dive bomb from DROP OFF starts immediately with zero attack loss.
        const float x_hp = step_biquad(x, bass_hpf_15, bass.hpf_z1, bass.hpf_z2);
        b_ring[bass.wr & kBassBufMask] = x_hp;

        const float ax = absf(x_hp);
        bass.env_fast += (ax - bass.env_fast) * (ax > bass.env_fast ? 0.015f : 0.0008f);
        bass.env_slow += (bass.env_fast - bass.env_slow) * 0.0004f;
        if (bass.env_fast < 0.0003f) {
            if (bass.silent_cnt < 10000u) bass.silent_cnt++;
        } else {
            bass.silent_cnt = 0u;
        }

        bass.lp_state += bass_lp_coeff * (x_hp - bass.lp_state);
        bass.lp_acc += bass.lp_state;
        bass.lp_cnt++;
        if (bass.lp_cnt >= kBassDecim) {
            lp_ring[bass.lp_wr & kBassLpMask] = bass.lp_acc * (1.0f / static_cast<float>(kBassDecim));
            bass.lp_wr++;
            bass.lp_acc = 0.0f;
            bass.lp_cnt = 0u;
        }

        // 2. Continuous pitch glide + clickless 0-latency pure bypass gate
        smooth_semi += semi_smooth_alpha * (target_semi - smooth_semi);
        const bool want_active = drop_on || (dive_cc > 0.5f) || (smooth_semi < -0.05f);
        if (want_active) {
            engage_fade += engage_fade_step;
            if (engage_fade > 1.0f) engage_fade = 1.0f;
        } else {
            engage_fade -= engage_fade_step;
            if (engage_fade < 0.0f) engage_fade = 0.0f;
        }

        if (engage_fade <= 0.0f && !want_active) {
            smooth_semi = 0.0f;
            bass.lag = kBassIdleLag;
            bass.lag2 = kBassIdleLag;
            bass.in_xfade = false;
            bass.xf_pos = 0u;
            bass.cooldown = 0u;
            bass.pres_z1 = bass.pres_z2 = 0.0f;
            bass.wr++;
            if (!bass.warm && bass.wr >= kBassBufSize) bass.warm = true;
            out[i] = x;
            continue;
        }

        // Compute dynamic pitch ratio: supports down to -36 semitones (alpha = 0.125) cleanly
        const float alpha = clampf(resona_exp2f(smooth_semi * (1.0f / 12.0f)), 0.10f, 1.0f);
        const float lag_inc = 1.0f - alpha;

        float wet = 0.0f;
        if (!bass.in_xfade) {
            wet = read_cubic_lag(bass.lag);
            if (!(bass.silent_cnt > 2400u && bass.lag >= kBassIdleLag - 2.0f && bass.lag <= kBassIdleLag + 2.0f)) {
                bass.lag += lag_inc;
            }
            if (bass.cooldown > 0u) bass.cooldown--;

            const bool transient_rising = kHoldAttack && (bass.env_fast > bass.env_slow * 1.45f) && (bass.env_fast > 0.02f);
            if (bass.silent_cnt > 1440u && bass.lag > kBassIdleLag + 16.0f && (bass.warm || bass.wr > 400u)) {
                bass.lag2 = kBassIdleLag;
                bass.in_xfade = true;
                bass.xf_pos = 0u;
            } else if ((bass.warm || bass.wr > 450u) && bass.cooldown == 0u) {
                const bool force_splice = (bass.lag >= 1800.0f);
                const bool check_now = (bass.lag >= 384.0f && !transient_rising && ((bass.wr & 7u) == 0u)) || force_splice;
                if (check_now) {
                    const uint32_t d_int = static_cast<uint32_t>(bass.lag);
                    const uint32_t pos1_abs = bass.wr - d_int;
                    bool corr_ok = false;
                    const uint32_t best_j = find_best_jump(pos1_abs, bass.lag, force_splice, corr_ok);
                    if (best_j > 0u && (corr_ok || force_splice)) {
                        bass.lag2 = bass.lag - static_cast<float>(best_j);
                        bass.in_xfade = true;
                        bass.xf_pos = 0u;
                    } else {
                        bass.cooldown = 96u;
                    }
                }
            }
        } else {
            const float w = fade_lut[bass.xf_pos < kBassFadeLen ? bass.xf_pos : (kBassFadeLen - 1u)];
            wet = read_cubic_lag(bass.lag) * (1.0f - w) + read_cubic_lag(bass.lag2) * w;
            bass.lag += lag_inc;
            bass.lag2 += lag_inc;
            bass.xf_pos++;
            if (bass.xf_pos >= kBassFadeLen) {
                bass.lag = bass.lag2;
                bass.in_xfade = false;
                bass.cooldown = 128u;
            }
        }
        bass.wr++;
        if (!bass.warm && bass.wr >= kBassBufSize) {
            bass.warm = true;
        }

        wet = step_biquad(wet, bass_pres_coeff, bass.pres_z1, bass.pres_z2);

        float y = x * (1.0f - engage_fade) + wet * engage_fade;
        if (!(y == y) || absf(y) > 4.0f) y = 0.0f;
        out[i] = y;
    }
}
