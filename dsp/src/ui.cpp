// ui.cpp: compact standalone module UI for ITG BOMBDROP DSP.
#include "ui.h"
#include <resona/ui.h>

namespace {

constexpr uint16_t COL_BG      = RESONA_RGB(10, 12, 16);
constexpr uint16_t COL_PANEL   = RESONA_RGB(22, 26, 34);
constexpr uint16_t COL_CRIMSON = RESONA_RGB(235, 36, 48);
constexpr uint16_t COL_ORANGE  = RESONA_RGB(255, 110, 32);
constexpr uint16_t COL_WHITE   = RESONA_RGB(242, 245, 250);
constexpr uint16_t COL_DIM     = RESONA_RGB(115, 126, 144);

inline float clampf(float v, float lo, float hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

}  // namespace

void screen_init(Screen &s, const char *title)
{
    s.title = title;
    for (uint32_t i = 0; i < P_COUNT; ++i) s.values[i] = kParams[i].def;
    s.focus = 1;
    s.editing = 0;
}

void screen_set(Screen &s, uint32_t index, float value)
{
    if (index < P_COUNT) {
        s.values[index] = clampf(value, kParams[index].min, kParams[index].max);
    }
}

void screen_tick(Screen &) {}

float screen_value(const Screen &s, uint32_t index)
{
    return index < P_COUNT ? s.values[index] : 0.0f;
}

int screen_event(Screen &s, const resona_event &e)
{
    if (e.input == RESONA_INPUT_SELECTOR) {
        if (e.kind == RESONA_EVENT_TURN) {
            s.focus = (s.focus + e.value) % static_cast<int>(P_COUNT);
            if (s.focus < 0) s.focus += static_cast<int>(P_COUNT);
        } else if (e.kind == RESONA_EVENT_CLICK) {
            s.editing = !s.editing;
        }
        return -1;
    }
    if (e.input == RESONA_INPUT_CUSTOMIZE) {
        const uint32_t idx = static_cast<uint32_t>(s.focus);
        if (e.kind == RESONA_EVENT_TURN) {
            const float step = (kParamExt[idx].step > 0.0f) ? kParamExt[idx].step : 4.0f;
            s.values[idx] = clampf(s.values[idx] + static_cast<float>(e.value) * step, kParams[idx].min, kParams[idx].max);
            return static_cast<int>(idx);
        } else if (e.kind == RESONA_EVENT_CLICK) {
            s.values[P_DROP_ON] = (s.values[P_DROP_ON] >= 0.5f) ? 0.0f : 1.0f;
            return static_cast<int>(P_DROP_ON);
        } else if (e.kind == RESONA_EVENT_LONG) {
            s.values[idx] = kParams[idx].def;
            return static_cast<int>(idx);
        }
    }
    return -1;
}

void screen_draw(const Screen &s, const resona_ui *ui)
{
    if (!ui || !ui->clear) return;
    ui->clear(ui->ctx, COL_BG);

    ui->rect(ui->ctx, 0, 0, ui->width, 24, COL_PANEL);
    ui->text(ui->ctx, 10, 6, 2u, COL_WHITE, s.title ? s.title : "ITG BOMBDROP");
    const bool active = (s.values[P_DROP_ON] >= 0.5f) || (s.values[P_DIVE] > 0.5f);
    resona_ui_ellipse_fill(ui, ui->width - 66, 12, 4, 4, active ? COL_CRIMSON : COL_DIM);
    ui->text(ui->ctx, ui->width - 56, 8, 1u, active ? COL_WHITE : COL_DIM, active ? "ACTIVE" : "BYPASS");

    const int w = 96;
    for (uint32_t i = 0; i < P_COUNT; ++i) {
        const int x = 8 + static_cast<int>(i) * 104;
        const bool sel = (static_cast<int>(i) == s.focus);
        ui->rect(ui->ctx, x, 34, w, 124, COL_PANEL);
        resona_ui_frame(ui, x, 34, w, 124, 1, sel ? COL_CRIMSON : COL_DIM);

        const int tw = resona_ui_text_width(1u, kParams[i].name);
        ui->text(ui->ctx, x + (w - tw) / 2, 42, 1u, sel ? COL_WHITE : COL_DIM, kParams[i].name);

        const uint16_t accent = (i == P_DROP_STEP) ? COL_ORANGE
                                : (i == P_DIVE)    ? COL_CRIMSON
                                                   : COL_WHITE;
        const float norm = (s.values[i] - kParams[i].min) / (kParams[i].max - kParams[i].min);
        const uint32_t dots_show = static_cast<uint32_t>(norm * 13.0f + 0.5f);
        resona_ui_dots(ui, x + 48, 92, 22, 22, -135, 270, 14u, 14u, 2u, COL_BG);
        if (dots_show > 0u) {
            resona_ui_dots(ui, x + 48, 92, 22, 22, -135, 270, 14u, dots_show, 3u, accent);
        }

        const char *val_str = "";
        char buf[12];
        if (i == P_DROP_ON) {
            val_str = kDropOnChoices[(s.values[i] >= 0.5f) ? 1 : 0];
        } else if (i == P_DROP_STEP) {
            int st = static_cast<int>(s.values[i] + 0.5f);
            if (st < 0) st = 0;
            if (st >= static_cast<int>(DROP_COUNT)) st = static_cast<int>(DROP_COUNT) - 1;
            val_str = kDropChoices[st];
        } else {
            const int semi = static_cast<int>(24.0f * (s.values[i] / 127.0f) + 0.5f);
            if (semi == 0) {
                buf[0] = '0'; buf[1] = 'S'; buf[2] = 'T'; buf[3] = '\0';
            } else {
                buf[0] = '-';
                int pos = 1;
                if (semi >= 10) buf[pos++] = static_cast<char>('0' + (semi / 10));
                buf[pos++] = static_cast<char>('0' + (semi % 10));
                buf[pos++] = 'S'; buf[pos++] = 'T'; buf[pos] = '\0';
            }
            val_str = buf;
        }
        const int vw = resona_ui_text_width(1u, val_str);
        ui->text(ui->ctx, x + (w - vw) / 2, 134, 1u, accent, val_str);
    }
}
