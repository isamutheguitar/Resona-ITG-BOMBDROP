// app.cpp: Dedicated Box App for ITG-BombDrop (org.itg.bombdrop-box).
//
// Controls:
//   SELECTOR turn       : Select base DROP step (-1 .. -7, OCT)
//   SELECTOR short push : Toggle DROP pitch shifter ON / OFF (OFF = 0-latency pure bypass when dive == 0)
//   SELECTOR long push  : Toggle lower-knob dive switch mode (MOMENTARY <-> TOGGLE, 550 ms hold)
//   CUSTOMIZE turn      : Rotary switch 5 TOE-HEEL presets (100ms-100ms .. 1600ms-1200ms)
//   CUSTOMIZE push      : Dive Bomb (-24st below current DROP setting; 0..-24st when DROP OFF)
// MIDI:
//   CC #80 : DROP ON/OFF (>=64 ON, <=63 OFF)
//   CC #81 : Base DROP step (-1 .. OCT)
//   CC #68 : External Expression / Dive amount (0..127 -> 0..-24st)
//   PC 0..7: Instant base DROP step recall
#include <resona/effects.hpp>
#include <resona/libc.h>
#include <resona/math.h>
#include <resona/platform.h>
#include <resona/rgb.h>
#include <resona/startup_helpers.h>
#include <resona/ui.h>
#include "itg_splash.h"

namespace {

static constexpr uint32_t kStoreMagic = 0x424D4431u;  // 'BMD1'
static constexpr uint16_t kStoreVersion = 1u;
static constexpr const char *kPackId = "org.itg.bombdrop-dsp";
static constexpr const char *kPackVersion = "0.1.0";

static constexpr uint32_t kTimerSelLongId = 1u;
static constexpr uint32_t kTimerPedalId = 2u;
static constexpr uint32_t kSelLongMs = 550u;
static constexpr uint32_t kTimerPedalMs = 16u;

// Left-half 8-segment arc geometry (inherited from ITG DROP)
static constexpr int32_t kArcSize = 116;
static constexpr int32_t kArcCx = 76;
static constexpr int32_t kArcCy = 84;

enum DspParam : uint32_t {
    P_DROP_ON = 0,
    P_DROP_STEP = 1,
    P_DIVE = 2,
};

enum DropStep : uint8_t {
    DROP_M1 = 0,
    DROP_M2 = 1,
    DROP_M3 = 2,
    DROP_M4 = 3,
    DROP_M5 = 4,
    DROP_M6 = 5,
    DROP_M7 = 6,
    DROP_OCT = 7,
    DROP_COUNT = 8,
};

enum SwMode : uint8_t {
    SW_MOMENT = 0,
    SW_TOGGLE = 1,
    SW_COUNT = 2,
};

enum FallbackPhase : uint8_t {
    FB_IDLE = 0,
    FB_DIVING = 1,
    FB_HOLD = 2,
};

struct DivePreset {
    uint16_t toe_ms;
    uint16_t heel_ms;
    const char *label;
};

static constexpr uint8_t kPresetCount = 5u;
static constexpr DivePreset kPresets[kPresetCount] = {
    { 100u,  100u, "100ms-100ms" },
    { 300u,  100u, "300ms-100ms" },
    { 800u,  300u, "800ms-300ms" },
    { 1600u, 600u, "1600ms-600ms" },
    { 1600u, 1200u, "1600ms-1200ms" },
};

static const int8_t kStepSemi[DROP_COUNT] = {
    -1, -2, -3, -4, -5, -6, -7, -12
};

static const char *const kStepMain[DROP_COUNT] = {
    "-1", "-2", "-3", "-4", "-5", "-6", "-7", "OCT"
};

struct BombStore {
    uint32_t magic;
    uint16_t version;
    uint8_t drop_on;     // 0: OFF (0st / pure bypass idle), 1: ON
    uint8_t drop_step;   // 0..7 (-1..-7, OCT)
    uint8_t preset_idx;  // 0..4
    uint8_t sw_mode;     // 0: MOMENT, 1: TOGGLE
    uint8_t reserved[6];
};

struct AppState {
    const resona_platform *p;
    resona::Effects fx;
    uint32_t handle;
    bool dsp_ready;
    int dsp_error;

    BombStore store;
    bool dirty;

    // Virtual pedal engine (inherited from ITG PitchBender)
    float virtual_pedal;   // 0.0 .. 127.0
    uint8_t midi_pedal;    // 0 .. 127
    bool midi_override;
    bool dive_target;      // true = sweeping/holding at TOE (-24st), false = returning/at HEEL (0st)
    bool has_cust_ev_key;
    FallbackPhase fb_phase;
    uint32_t fb_hold_until_ms;
    uint32_t last_pedal_ms;

    // Upper-knob (SELECTOR) long-press state machine
    bool sel_pressed;
    bool sel_long_handled;
    bool sel_has_ev_key;
    bool sel_suppress_click;
    uint32_t sel_press_ms;
    uint32_t now_ms;

    // LED state tracking
    bool led_init;
    uint8_t led_key;

    // Pre-rendered arc LUT for 8-segment DROP dial
    uint8_t *arc_lut;  // kArcSize * kArcSize: 0..7 = segment, 255 = empty
};

// Palette (RGB565)
static constexpr uint16_t COL_BG       = RESONA_RGB(6, 7, 10);
static constexpr uint16_t COL_PANEL    = RESONA_RGB(18, 22, 30);
static constexpr uint16_t COL_WHITE    = RESONA_RGB(246, 248, 252);
static constexpr uint16_t COL_SILVER   = RESONA_RGB(205, 212, 226);
static constexpr uint16_t COL_CRIMSON  = RESONA_RGB(238, 30, 48);
static constexpr uint16_t COL_ORANGE   = RESONA_RGB(255, 86, 20);
static constexpr uint16_t COL_AMBER    = RESONA_RGB(255, 184, 24);
static constexpr uint16_t COL_CYAN     = RESONA_RGB(0, 205, 240);
static constexpr uint16_t COL_DARK_ORG = RESONA_RGB(86, 32, 14);
static constexpr uint16_t COL_CHARCOAL = RESONA_RGB(48, 53, 64);
static constexpr uint16_t COL_TRACK    = RESONA_RGB(30, 35, 44);
static constexpr uint16_t COL_BORDER   = RESONA_RGB(56, 64, 80);
static constexpr uint16_t COL_DIM      = RESONA_RGB(115, 122, 136);

inline int32_t clampi(int32_t v, int32_t lo, int32_t hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

inline float clampf(float v, float lo, float hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

float fast_atan2f(float y, float x)
{
    const float ax = resona_fabsf(x);
    const float ay = resona_fabsf(y);
    if (ax < 1e-8f && ay < 1e-8f) return 0.0f;
    const float mn = ax < ay ? ax : ay;
    const float mx = ax > ay ? ax : ay;
    const float a = mn / mx;
    const float s = a * a;
    float r = ((-0.0464964749f * s + 0.15931422f) * s - 0.327622764f) * s * a + a;
    if (ay > ax) r = 1.57079637f - r;
    if (x < 0.0f) r = 3.14159265f - r;
    if (y < 0.0f) r = -r;
    return r;
}

void build_luts(AppState &s)
{
    s.arc_lut = static_cast<uint8_t *>(s.p->alloc(static_cast<size_t>(kArcSize * kArcSize), 16u));
    if (!s.arc_lut) return;

    const int32_t half = kArcSize / 2;
    // 8 radial wedges spanning [-144 .. +144) deg around 12 o'clock
    // Step = 36.0 deg; wedge width = 29.0 deg; outer R = 56, inner R = 36
    for (int32_t py = 0; py < kArcSize; ++py) {
        const float dy = static_cast<float>(py - half);
        for (int32_t px = 0; px < kArcSize; ++px) {
            const float dx = static_cast<float>(px - half);
            const float r2 = dx * dx + dy * dy;
            uint8_t val = 255u;
            if (r2 >= 36.0f * 36.0f && r2 <= 56.0f * 56.0f) {
                const float deg = fast_atan2f(dx, -dy) * (180.0f / 3.14159265f);
                const float rel = deg + 144.0f;
                if (rel >= 0.0f && rel < 288.0f) {
                    const int32_t seg = static_cast<int32_t>(rel / 36.0f);
                    const float within = rel - static_cast<float>(seg) * 36.0f;
                    if (seg >= 0 && seg < DROP_COUNT && within >= 3.5f && within <= 32.5f) {
                        val = static_cast<uint8_t>(seg);
                    }
                }
            }
            s.arc_lut[py * kArcSize + px] = val;
        }
    }
}

void store_defaults(BombStore &st)
{
    st.magic = kStoreMagic;
    st.version = kStoreVersion;
    st.drop_on = 1u;
    st.drop_step = DROP_M3;
    st.preset_idx = 0u;
    st.sw_mode = SW_MOMENT;
    for (unsigned i = 0u; i < sizeof(st.reserved); ++i) st.reserved[i] = 0u;
}

void store_load(AppState &s)
{
    BombStore loaded{};
    if (s.p->app_store_read &&
        s.p->app_store_read(0u, &loaded, sizeof(loaded)) == RESONA_OK &&
        loaded.magic == kStoreMagic &&
        loaded.version == kStoreVersion) {
        loaded.drop_on = loaded.drop_on ? 1u : 0u;
        loaded.drop_step = static_cast<uint8_t>(clampi(loaded.drop_step, 0, DROP_COUNT - 1));
        loaded.preset_idx = static_cast<uint8_t>(clampi(loaded.preset_idx, 0, kPresetCount - 1));
        loaded.sw_mode = (loaded.sw_mode != 0u) ? SW_TOGGLE : SW_MOMENT;
        s.store = loaded;
        return;
    }
    store_defaults(s.store);
}

void store_save(AppState &s)
{
    if (!s.p->app_store_write) return;
    s.store.magic = kStoreMagic;
    s.store.version = kStoreVersion;
    (void)s.p->app_store_write(0u, &s.store, sizeof(s.store));
}

inline float current_dive_cc(const AppState &s)
{
    return s.midi_override ? static_cast<float>(s.midi_pedal) : s.virtual_pedal;
}

void sync_all_dsp(AppState &s)
{
    if (!s.dsp_ready) return;
    s.fx.param(s.handle, P_DROP_ON, s.store.drop_on ? 1.0f : 0.0f);
    s.fx.param(s.handle, P_DROP_STEP, static_cast<float>(s.store.drop_step));
    s.fx.param(s.handle, P_DIVE, current_dive_cc(s));
}

void sync_input_policy(AppState &s)
{
    if (!s.p->input_config) return;
    // Upper knob: release click so 550ms long-press switch mode toggle never double-fires click
    (void)s.p->input_config(RESONA_INPUT_SELECTOR, 0u);
    // Lower knob: release-tracking in MOMENTARY, immediate press-on-down in TOGGLE
    const uint32_t cust_flags = (s.store.sw_mode == SW_MOMENT) ? 0u : RESONA_INPUT_PRESS_ON_DOWN;
    (void)s.p->input_config(RESONA_INPUT_CUSTOMIZE, cust_flags);
}

void connect_dsp(AppState &s)
{
    if (s.handle) {
        s.fx.clear_routes();
        (void)s.fx.commit();
        (void)s.fx.destroy(s.handle);
        s.handle = 0u;
    } else {
        s.dsp_error = s.fx.begin(s.p);
        if (s.dsp_error != RESONA_OK) {
            s.dsp_ready = false;
            return;
        }
    }

    s.dsp_ready = false;
    s.fx.clear_error();
    s.handle = s.fx.pack(kPackId, kPackVersion);
    if (!s.handle && (s.fx.error() == RESONA_ERR_PACK_ID || s.fx.error() == RESONA_ERR_PACK_VERSION)) {
        s.fx.clear_error();
        s.handle = s.fx.pack(kPackId);
    }
    if (!s.handle) {
        s.dsp_error = s.fx.error();
        return;
    }

    s.fx.clear_routes();
    s.fx.connect(s.fx.Guitar, s.handle, 1.0f, 0u, 0u);
    s.fx.output(s.handle, 1.0f);
    s.fx.capture(s.handle, 1.0f);
    s.fx.connect(s.fx.Usb, s.fx.Output, 1.0f, 0u, 0u);
    s.fx.connect(s.fx.Usb, s.fx.Output, 1.0f, 1u, 1u);

    s.dsp_error = s.fx.commit();
    if (s.dsp_error == RESONA_OK) {
        (void)s.fx.enable(s.handle, true);
        s.dsp_ready = true;
        sync_all_dsp(s);
    }
}

void update_rgb(AppState &s, bool force)
{
    if (!s.p->rgb_set) return;
    const float cc = current_dive_cc(s);
    const bool diving = (cc > 1.5f);
    const bool drop_on = (s.store.drop_on != 0u);
    const uint8_t key = static_cast<uint8_t>((drop_on ? 1u : 0u) | (diving ? (2u + static_cast<uint8_t>(cc * 0.25f)) : 0u));
    if (!force && s.led_init && s.led_key == key) return;
    s.led_init = true;
    s.led_key = key;

    resona_rgb_config cfg;
    if (diving) {
        const float n = clampf(cc / 127.0f, 0.0f, 1.0f);
        const uint8_t r = 255u;
        const uint8_t g = static_cast<uint8_t>(180.0f * (1.0f - n));
        const uint8_t b = 16u;
        cfg = resona_rgb_solid(r, g, b, 210u);
    } else if (drop_on) {
        cfg = resona_rgb_solid(240u, 14u, 26u, 165u);
    } else {
        cfg = resona_rgb_solid(0u, 0u, 0u, 0u);
    }
    (void)s.p->rgb_set(&cfg);
}

void step_virtual_pedal(AppState &s, uint32_t now_ms)
{
    if (now_ms <= s.last_pedal_ms) return;
    uint32_t dt = now_ms - s.last_pedal_ms;
    s.last_pedal_ms = now_ms;
    if (dt > 100u) dt = 100u;

    if (s.midi_override) return;

    const DivePreset &pr = kPresets[s.store.preset_idx];
    const float prev = s.virtual_pedal;
    if (s.dive_target) {
        const float toe_ms = static_cast<float>(pr.toe_ms > 0u ? pr.toe_ms : 10u);
        s.virtual_pedal = clampf(s.virtual_pedal + 127.0f * (static_cast<float>(dt) / toe_ms), 0.0f, 127.0f);
    } else {
        const float heel_ms = static_cast<float>(pr.heel_ms > 0u ? pr.heel_ms : 10u);
        s.virtual_pedal = clampf(s.virtual_pedal - 127.0f * (static_cast<float>(dt) / heel_ms), 0.0f, 127.0f);
    }

    if (s.fb_phase != FB_IDLE && s.dive_target) {
        if (s.fb_phase == FB_DIVING && s.virtual_pedal >= 127.0f) {
            s.fb_phase = FB_HOLD;
            s.fb_hold_until_ms = now_ms + 180u;
        } else if (s.fb_phase == FB_HOLD && static_cast<int32_t>(now_ms - s.fb_hold_until_ms) >= 0) {
            s.dive_target = false;
            s.fb_phase = FB_IDLE;
        }
    }

    if (s.virtual_pedal != prev) {
        if (s.dsp_ready) {
            s.fx.param(s.handle, P_DIVE, s.virtual_pedal);
        }
        update_rgb(s, false);
        s.dirty = true;
    }
}

void draw_filled_circle(uint16_t *px, uint32_t stride, int32_t cx, int32_t cy, int32_t r, uint16_t col)
{
    const int32_t r2 = r * r;
    for (int32_t dy = -r; dy <= r; ++dy) {
        const int32_t py = cy + dy;
        if (py < 0 || py >= 172) continue;
        for (int32_t dx = -r; dx <= r; ++dx) {
            if (dx * dx + dy * dy <= r2) {
                const int32_t px_x = cx + dx;
                if (px_x >= 0 && px_x < 320) px[py * stride + px_x] = col;
            }
        }
    }
}

void draw_rounded_pill(uint16_t *px, uint32_t stride, int32_t x, int32_t y, int32_t w, int32_t h, int32_t r,
                       uint16_t fill, uint16_t border, bool draw_border)
{
    const int32_t r_in = r - 1;
    const int32_t r2 = r * r;
    const int32_t ri2 = r_in * r_in;
    for (int32_t dy = 0; dy < h; ++dy) {
        const int32_t py = y + dy;
        if (py < 0 || py >= 172) continue;
        for (int32_t dx = 0; dx < w; ++dx) {
            const int32_t px_x = x + dx;
            if (px_x < 0 || px_x >= 320) continue;

            int32_t cx = dx;
            if (dx < r) cx = r;
            else if (dx >= w - r) cx = w - r - 1;
            int32_t cy = dy;
            if (dy < r) cy = r;
            else if (dy >= h - r) cy = h - r - 1;

            const int32_t ddx = dx - cx;
            const int32_t ddy = dy - cy;
            const int32_t d2 = ddx * ddx + ddy * ddy;
            if (d2 <= r2) {
                if (draw_border && d2 > ri2) {
                    px[py * stride + px_x] = border;
                } else {
                    px[py * stride + px_x] = fill;
                }
            }
        }
    }
}

void draw_down_arrow(resona_ui *ui, int32_t cx, int32_t top_y, uint16_t col)
{
    ui->rect(ui->ctx, cx - 2, top_y, 5, 14, col);
    for (int32_t row = 0; row < 8; ++row) {
        const int32_t half_w = 7 - row;
        ui->rect(ui->ctx, cx - half_w, top_y + 11 + row, 2 * half_w + 1, 1, col);
    }
}

void draw_screen(AppState &s)
{
    uint16_t *px = nullptr;
    uint32_t stride = 0u;
    resona_ui *ui = s.p->screen_begin(&px, &stride);
    if (!ui || !px) return;

    ui->clear(ui->ctx, COL_BG);

    const bool drop_on = (s.store.drop_on != 0u);
    const uint8_t step = s.store.drop_step;
    const float dive_cc = current_dive_cc(s);
    const float dive_norm = clampf(dive_cc / 127.0f, 0.0f, 1.0f);
    const bool diving = (dive_cc > 0.5f);
    const bool any_active = drop_on || diving;

    const int32_t dive_semi = -static_cast<int32_t>(24.0f * dive_norm + 0.5f);
    const int32_t base_semi = drop_on ? static_cast<int32_t>(kStepSemi[step]) : 0;
    const int32_t total_semi = base_semi + dive_semi;

    // 1. Header Bar (Y: 0..24)
    const uint16_t hdr_col = any_active ? COL_WHITE : COL_DIM;
    ui->text(ui->ctx, 6, 6, 2u, hdr_col, "ITG-BOMBDROP");
    ui->text(ui->ctx, 7, 6, 2u, hdr_col, "ITG-BOMBDROP");

    // Switch mode pill (MOMENT / TOGGLE) in header center-right
    const bool is_tgl = (s.store.sw_mode == SW_TOGGLE);
    const uint16_t sw_col = is_tgl ? COL_AMBER : COL_CYAN;
    draw_rounded_pill(px, stride, 156, 3, 56, 18, 9, COL_PANEL, sw_col, true);
    const char *sw_txt = is_tgl ? "TOGGLE" : "MOMENT";
    const int32_t sw_tw = resona_ui_text_width(1u, sw_txt);
    ui->text(ui->ctx, 156 + (56 - sw_tw) / 2, 9, 1u, sw_col, sw_txt);

    // Status LED + text on top right
    if (diving) {
        draw_filled_circle(px, stride, 224, 12, 5, COL_ORANGE);
        ui->text(ui->ctx, 234, 6, 2u, COL_ORANGE, "DIVE");
        ui->text(ui->ctx, 235, 6, 2u, COL_ORANGE, "DIVE");
    } else if (drop_on) {
        draw_filled_circle(px, stride, 224, 12, 5, COL_CRIMSON);
        ui->text(ui->ctx, 234, 6, 2u, COL_WHITE, "ACTIVE");
    } else {
        draw_filled_circle(px, stride, 224, 12, 5, COL_CHARCOAL);
        ui->text(ui->ctx, 234, 6, 2u, COL_DIM, "BYPASS");
    }

    // 2. Left Half (X: 0..152): Inherited ITG-DROP 8-segment arc gauge & readout
    if (s.arc_lut) {
        const int32_t ox = kArcCx - kArcSize / 2;
        const int32_t oy = kArcCy - kArcSize / 2;
        const uint16_t active_seg_col = drop_on ? COL_ORANGE : COL_DARK_ORG;
        for (int32_t y = 0; y < kArcSize; ++y) {
            const int32_t py = oy + y;
            if (py < 0 || py >= 172) continue;
            for (int32_t x = 0; x < kArcSize; ++x) {
                const uint8_t seg = s.arc_lut[y * kArcSize + x];
                if (seg < DROP_COUNT) {
                    const int32_t pxx = ox + x;
                    if (pxx >= 0 && pxx < 320) {
                        px[py * stride + pxx] = (seg == step) ? active_seg_col : COL_CHARCOAL;
                    }
                }
            }
        }
    }

    // Bottom arc legend: OCT
    ui->text(ui->ctx, 68, 127, 1u, (drop_on && step == DROP_OCT) ? COL_WHITE : COL_DIM, "OCT");

    // Center readout inside arc
    const uint16_t readout_col = drop_on ? COL_WHITE : COL_DIM;
    if (!drop_on) {
        ui->text(ui->ctx, 59, 64, 2u, COL_DIM, "OFF");
        char wait_buf[10];
        if (step < DROP_OCT) {
            s.p->format(wait_buf, sizeof(wait_buf), "(%s)", kStepMain[step]);
        } else {
            s.p->format(wait_buf, sizeof(wait_buf), "(OCT)");
        }
        const int32_t ww = resona_ui_text_width(1u, wait_buf);
        ui->text(ui->ctx, kArcCx - ww / 2, 88, 1u, COL_DIM, wait_buf);
        ui->text(ui->ctx, kArcCx - resona_ui_text_width(1u, diving ? "0->-24" : "READY") / 2,
                 102, 1u, diving ? COL_ORANGE : COL_CHARCOAL, diving ? "0->-24" : "READY");
    } else if (step < DROP_OCT) {
        ui->text(ui->ctx, 47, 62, 3u, readout_col, kStepMain[step]);
        ui->text(ui->ctx, 48, 62, 3u, readout_col, kStepMain[step]);
        draw_down_arrow(ui, 95, 62, readout_col);
        ui->text(ui->ctx, 54, 92, 2u, readout_col, "SEMI");
    } else {
        ui->text(ui->ctx, 47, 64, 2u, readout_col, "OCT");
        draw_down_arrow(ui, 97, 62, readout_col);
        ui->text(ui->ctx, 48, 92, 2u, readout_col, "-12ST");
    }

    // 3. Right Half (X: 152..314, Y: 28..141): Prominent Top-to-Bottom 12-Segment Dive Meter
    ui->rect(ui->ctx, 152, 27, 162, 114, COL_PANEL);
    resona_ui_frame(ui, 152, 27, 162, 114, 1, diving ? COL_ORANGE : COL_BORDER);

    // Left column of right half: numeric DIVE amount & total semitones
    ui->text(ui->ctx, 162, 35, 1u, diving ? COL_ORANGE : COL_SILVER, "DIVE");

    char dive_buf[8];
    if (dive_semi == 0) {
        s.p->format(dive_buf, sizeof(dive_buf), "  0");
    } else {
        s.p->format(dive_buf, sizeof(dive_buf), "%d", dive_semi);
    }
    const uint16_t dive_num_col = (dive_semi <= -16) ? COL_CRIMSON : (diving ? COL_ORANGE : COL_DIM);
    ui->text(ui->ctx, 160, 50, 3u, dive_num_col, dive_buf);
    ui->text(ui->ctx, 161, 50, 3u, dive_num_col, dive_buf);
    ui->text(ui->ctx, 162, 76, 1u, COL_DIM, "ST (-24 MAX)");

    // Total effective shift readout (down to -36st at OCT)
    char sum_buf[14];
    s.p->format(sum_buf, sizeof(sum_buf), "SUM:%3dst", total_semi);
    ui->text(ui->ctx, 160, 96, 1u, any_active ? COL_WHITE : COL_DIM, sum_buf);

    // Target mode mini pill
    const char *tgt_txt = s.dive_target ? "TOE (DOWN)" : "HEEL (UP)";
    ui->text(ui->ctx, 160, 116, 1u, s.dive_target ? COL_AMBER : COL_DIM, tgt_txt);

    // Main 12-segment vertical meter (stretches top -> bottom along Y: 33..135)
    constexpr int32_t kBarX = 248;
    constexpr int32_t kBarW = 58;
    constexpr int32_t kSegTopY = 33;
    constexpr int32_t kSegH = 6;
    constexpr int32_t kSegStep = 8;

    ui->rect(ui->ctx, kBarX - 3, kSegTopY - 3, kBarW + 6, 12 * kSegStep + 4, COL_BG);
    resona_ui_frame(ui, kBarX - 3, kSegTopY - 3, kBarW + 6, 12 * kSegStep + 4, 1, COL_BORDER);

    int32_t lit_segs = static_cast<int32_t>(dive_norm * 12.0f + 0.49f);
    if (dive_norm > 0.01f && lit_segs < 1) lit_segs = 1;
    if (lit_segs > 12) lit_segs = 12;

    for (int32_t seg = 0; seg < 12; ++seg) {
        const int32_t sy = kSegTopY + seg * kSegStep;
        uint16_t seg_col = COL_TRACK;
        if (seg < lit_segs) {
            if (seg < 4) {
                seg_col = COL_AMBER;
            } else if (seg < 8) {
                seg_col = COL_ORANGE;
            } else {
                seg_col = COL_CRIMSON;
            }
        }
        ui->rect(ui->ctx, kBarX, sy, kBarW, kSegH, seg_col);
        if (seg < lit_segs && seg == lit_segs - 1) {
            // Crisp bright tip on active front edge
            ui->rect(ui->ctx, kBarX, sy + kSegH - 2, kBarW, 2, COL_WHITE);
        }
    }

    // 4. Bottom Preset Bar (Y: 145..170): 5 rotary dots + large preset value string
    ui->rect(ui->ctx, 6, 145, 308, 24, COL_PANEL);
    resona_ui_frame(ui, 6, 145, 308, 24, 1, COL_BORDER);

    // 5 rotary preset dots
    for (uint8_t i = 0u; i < kPresetCount; ++i) {
        const int32_t dcx = 20 + static_cast<int32_t>(i) * 14;
        const bool cur = (i == s.store.preset_idx);
        draw_filled_circle(px, stride, dcx, 157, cur ? 4 : 3, cur ? COL_AMBER : COL_CHARCOAL);
    }

    char p_num[6];
    s.p->format(p_num, sizeof(p_num), "P%u", static_cast<unsigned>(s.store.preset_idx + 1u));
    ui->text(ui->ctx, 94, 150, 2u, COL_AMBER, p_num);

    const char *plbl = kPresets[s.store.preset_idx].label;
    ui->text(ui->ctx, 130, 150, 2u, COL_WHITE, plbl);

    // Optional warning if DSP pack is missing on real hardware
    if (s.dsp_error != RESONA_OK && s.dsp_error != RESONA_ERR_UNSUPPORTED) {
        ui->rect(ui->ctx, 8, 128, 304, 14, COL_CRIMSON);
        ui->text(ui->ctx, 14, 131, 1u, COL_WHITE, "INSTALL ITG BOMBDROP DSP (0.1.0)");
    }

    s.p->screen_present(0, 0, 320, 172);
    s.dirty = false;
}

void toggle_drop_on(AppState &s)
{
    s.store.drop_on = s.store.drop_on ? 0u : 1u;
    store_save(s);
    if (s.dsp_ready) {
        s.fx.param(s.handle, P_DROP_ON, s.store.drop_on ? 1.0f : 0.0f);
    }
    update_rgb(s, false);
    s.dirty = true;
}

void toggle_sw_mode(AppState &s)
{
    s.store.sw_mode = (s.store.sw_mode == SW_MOMENT) ? SW_TOGGLE : SW_MOMENT;
    s.dive_target = false;
    s.fb_phase = FB_IDLE;
    store_save(s);
    sync_input_policy(s);
    s.dirty = true;
}

int init(void *state, const resona_platform *platform)
{
    AppState *s = static_cast<AppState *>(state);
    s->p = platform;
    s->dirty = true;
    s->virtual_pedal = 0.0f;
    s->midi_pedal = 0u;
    s->midi_override = false;
    s->dive_target = false;
    s->has_cust_ev_key = false;
    s->fb_phase = FB_IDLE;
    s->fb_hold_until_ms = 0u;
    s->last_pedal_ms = 0u;

    s->sel_pressed = false;
    s->sel_long_handled = false;
    s->sel_has_ev_key = false;
    s->sel_suppress_click = false;
    s->sel_press_ms = 0u;
    s->now_ms = 0u;
    s->led_init = false;
    s->led_key = 0u;
    s->arc_lut = nullptr;

    const int splash = resona_startup_splash_apply(platform, kItgSplash, sizeof kItgSplash);
    if (splash < 0 && splash != RESONA_ERR_UNSUPPORTED && platform && platform->log) {
        platform->log("ITG Splash: boot animation could not be saved");
    }

    store_load(*s);
    build_luts(*s);
    sync_input_policy(*s);
    connect_dsp(*s);
    update_rgb(*s, true);
    draw_screen(*s);

    if (platform && platform->timer_start) {
        (void)platform->timer_start(kTimerPedalId, kTimerPedalMs, 0u);
    }
    return 0;
}

void event(void *state, const resona_app_event *ev)
{
    AppState *s = static_cast<AppState *>(state);
    if (!ev) return;
    s->now_ms = ev->time_ms;

    switch (ev->kind) {
        case RESONA_APP_EV_INPUT: {
            const resona_event &in = ev->u.input;
            if (in.input == RESONA_INPUT_SELECTOR) {
                if (in.kind == RESONA_EVENT_TURN) {
                    const int32_t next = clampi(static_cast<int32_t>(s->store.drop_step) + in.value,
                                                0, static_cast<int32_t>(DROP_COUNT) - 1);
                    if (next != static_cast<int32_t>(s->store.drop_step)) {
                        s->store.drop_step = static_cast<uint8_t>(next);
                        store_save(*s);
                        if (s->dsp_ready) s->fx.param(s->handle, P_DROP_STEP, static_cast<float>(next));
                        s->dirty = true;
                    }
                } else if (in.kind == RESONA_EVENT_LONG) {
                    if (!s->sel_long_handled) {
                        toggle_sw_mode(*s);
                        if (s->sel_pressed) s->sel_long_handled = true;
                        if (s->sel_has_ev_key) s->sel_suppress_click = true;
                    }
                } else if (in.kind == RESONA_EVENT_CLICK) {
                    if (s->sel_suppress_click) {
                        s->sel_suppress_click = false;
                    } else if (!s->sel_has_ev_key) {
                        toggle_drop_on(*s);
                    }
                }
            } else if (in.input == RESONA_INPUT_CUSTOMIZE) {
                if (in.kind == RESONA_EVENT_TURN) {
                    // Rotary switch across 5 TOE-HEEL presets
                    int32_t next = (static_cast<int32_t>(s->store.preset_idx) + in.value) % static_cast<int32_t>(kPresetCount);
                    if (next < 0) next += static_cast<int32_t>(kPresetCount);
                    s->store.preset_idx = static_cast<uint8_t>(next);
                    store_save(*s);
                    s->dirty = true;
                } else if (!s->has_cust_ev_key &&
                           (in.kind == RESONA_EVENT_CLICK || in.kind == RESONA_EVENT_LONG)) {
                    // Fallback when raw EV_KEY isn't sent (e.g. desktop app preview)
                    s->midi_override = false;
                    s->last_pedal_ms = s->now_ms;
                    if (s->store.sw_mode == SW_TOGGLE) {
                        s->dive_target = !s->dive_target;
                        s->fb_phase = FB_IDLE;
                    } else {
                        s->dive_target = true;
                        s->fb_phase = FB_DIVING;
                    }
                    s->dirty = true;
                }
            }
            break;
        }
        case RESONA_APP_EV_KEY: {
            if (ev->u.key.key == 0u) {
                // Upper knob (SELECTOR): 550 ms long press toggles switch mode; short release toggles DROP ON/OFF
                s->sel_has_ev_key = true;
                if (ev->u.key.down != 0u) {
                    s->sel_pressed = true;
                    s->sel_long_handled = false;
                    s->sel_suppress_click = false;
                    s->sel_press_ms = ev->time_ms;
                    if (s->p->timer_start) {
                        (void)s->p->timer_start(kTimerSelLongId, kSelLongMs, 0u);
                    }
                } else {
                    if (s->p->timer_stop) s->p->timer_stop(kTimerSelLongId);
                    if (s->sel_pressed) {
                        if (s->sel_long_handled) {
                            s->sel_suppress_click = true;
                        } else {
                            toggle_drop_on(*s);
                        }
                    }
                    s->sel_pressed = false;
                    s->sel_long_handled = false;
                }
            } else {
                // Lower knob (CUSTOMIZE): Momentary hold-to-dive or Toggle press
                s->has_cust_ev_key = true;
                s->fb_phase = FB_IDLE;
                if (s->store.sw_mode == SW_MOMENT) {
                    s->midi_override = false;
                    s->dive_target = (ev->u.key.down != 0u);
                    s->last_pedal_ms = s->now_ms;
                    s->dirty = true;
                } else if (ev->u.key.down != 0u) {
                    s->midi_override = false;
                    s->dive_target = !s->dive_target;
                    s->last_pedal_ms = s->now_ms;
                    s->dirty = true;
                }
            }
            break;
        }
        case RESONA_APP_EV_TIMER: {
            if (ev->u.timer.id == kTimerSelLongId && s->sel_pressed && !s->sel_long_handled) {
                s->sel_long_handled = true;
                s->sel_suppress_click = true;
                toggle_sw_mode(*s);
            } else if (ev->u.timer.id == kTimerPedalId) {
                step_virtual_pedal(*s, ev->time_ms);
            }
            break;
        }
        case RESONA_APP_EV_MIDI: {
            if (ev->u.midi.len >= 2u && ev->u.midi.data) {
                const uint8_t status = ev->u.midi.data[0] & 0xF0u;
                if (status == 0xB0u && ev->u.midi.len >= 3u) {
                    const uint8_t cc = ev->u.midi.data[1] & 0x7Fu;
                    const uint8_t val = ev->u.midi.data[2] & 0x7Fu;
                    if (cc == 80u) {
                        const uint8_t on = (val >= 64u) ? 1u : 0u;
                        if (on != s->store.drop_on) {
                            s->store.drop_on = on;
                            store_save(*s);
                            if (s->dsp_ready) s->fx.param(s->handle, P_DROP_ON, on ? 1.0f : 0.0f);
                            update_rgb(*s, false);
                            s->dirty = true;
                        }
                    } else if (cc == 81u) {
                        const uint8_t next = static_cast<uint8_t>(clampi((val * 8) / 128, 0, DROP_COUNT - 1));
                        if (next != s->store.drop_step) {
                            s->store.drop_step = next;
                            store_save(*s);
                            if (s->dsp_ready) s->fx.param(s->handle, P_DROP_STEP, static_cast<float>(next));
                            s->dirty = true;
                        }
                    } else if (cc == 68u) {
                        s->midi_override = true;
                        s->midi_pedal = val;
                        if (s->dsp_ready) s->fx.param(s->handle, P_DIVE, static_cast<float>(val));
                        update_rgb(*s, false);
                        s->dirty = true;
                    }
                } else if (status == 0xC0u) {
                    const uint8_t pc = ev->u.midi.data[1] & 0x7Fu;
                    if (pc < DROP_COUNT) {
                        s->store.drop_step = pc;
                        store_save(*s);
                        if (s->dsp_ready) s->fx.param(s->handle, P_DROP_STEP, static_cast<float>(pc));
                        s->dirty = true;
                    }
                }
            }
            break;
        }
        case RESONA_APP_EV_CHANGED: {
            if (ev->u.changed.what == RESONA_CHANGED_MODELS) {
                connect_dsp(*s);
                s->dirty = true;
            }
            break;
        }
        case RESONA_APP_EV_AUDIO: {
            if (s->dsp_ready) sync_all_dsp(*s);
            break;
        }
        default:
            break;
    }
}

void frame(void *state, uint32_t ms)
{
    AppState *s = static_cast<AppState *>(state);
    s->now_ms = ms;
    if (s->sel_pressed && !s->sel_long_handled && (ms - s->sel_press_ms >= kSelLongMs)) {
        s->sel_long_handled = true;
        s->sel_suppress_click = true;
        toggle_sw_mode(*s);
    }
    step_virtual_pedal(*s, ms);
    if (s->dirty) {
        draw_screen(*s);
    }
}

const resona_app kApp = {
    RESONA_PLATFORM_VERSION, sizeof(resona_app),
    RESONA_APP_ID, RESONA_APP_NAME, RESONA_APP_VERSION,
    sizeof(AppState), 32768u,
    init, event, frame,
};

}  // namespace

extern "C" RESONA_EXPORT const resona_app *resona_app_get(void)
{
    return &kApp;
}
