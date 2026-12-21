// BombDropDsp.hpp: 48kHz WSOLA Polyphonic Drop + -24st Dive Bomb DSP (max -36st).
// When DROP is OFF and DIVE == 0, outputs 0-latency pure bypass while continuously warming WSOLA rings.
// Fixed internal voicing: CLARITY = 50%, ATTACK = 50%.
#ifndef BOMBDROP_DSP_HPP
#define BOMBDROP_DSP_HPP

#include <stdint.h>
#include "params.h"

class BombDropDsp {
public:
    static constexpr uint32_t kBassBufSize = 8192u;                    // 170.7 ms @ 48 kHz (supports down to -36st)
    static constexpr uint32_t kBassBufMask = kBassBufSize - 1u;
    static constexpr uint32_t kBassDecim = 8u;                         // 48 kHz -> 6 kHz
    static constexpr uint32_t kBassLpSize = kBassBufSize / kBassDecim; // 1024
    static constexpr uint32_t kBassLpMask = kBassLpSize - 1u;
    static constexpr uint32_t kBassFadeLen = 384u;                     // 8 ms Hann crossfade @ 48 kHz
    static constexpr float kBassIdleLag = 128.0f;                      // 2.67 ms idle/attack lag @ 48 kHz
    static constexpr float kFixedClarityPct = 50.0f;
    static constexpr float kFixedAttackPct = 50.0f;

private:
    struct PsramArena {
        float bass_fade_lut[kBassFadeLen];
        float bass_ring[kBassBufSize];
    };

public:
    static constexpr uint32_t kPsramBytes = static_cast<uint32_t>(sizeof(PsramArena));

    void init(float sample_rate, void *psram_mem = nullptr, uint32_t psram_bytes = 0u);
    void reset();
    void set_param(uint32_t index, float value);
    void process(const float *in, float *out, uint32_t frames);

private:
    struct WsolaState {
        uint32_t wr;
        uint32_t lp_wr;
        uint32_t lp_cnt;
        uint32_t xf_pos;
        uint32_t cooldown;
        uint32_t silent_cnt;
        float lp_state;
        float lp_acc;
        float lag;
        float lag2;
        bool in_xfade;
        bool warm;
        float env_fast;
        float env_slow;
        float hpf_z1, hpf_z2;
        float pres_z1, pres_z2;
    };

    void init_tables();
    void reset_wsola();
    uint32_t find_best_jump(uint32_t pos1_abs, float cur_lag, bool force, bool &corr_ok) const;

    PsramArena *psram;

    float fs;
    bool drop_on;
    uint32_t drop_step;
    float dive_cc;          // 0.0 .. 127.0 -> 0 .. -24 semitones

    float engage_fade;      // 0.0 = 0-latency pure bypass, 1.0 = active
    float engage_fade_step; // 4 ms clickless crossfade
    float smooth_semi;      // 5 ms smoothed total semitones
    float semi_smooth_alpha;

    float bass_hpf_15[5];
    float bass_pres_coeff[5];
    float bass_lp_coeff;
    float bass_lp_ring[kBassLpSize];

    WsolaState bass;
};

#endif
