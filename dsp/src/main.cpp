// main.cpp: Resona module entrypoint for ITG BOMBDROP DSP (ABI2, Fast State + PSRAM).
#include <stddef.h>
#include <resona/math.h>
#include <resona/memory.h>
#include <resona/module.h>
#include <resona/parameters.h>
#include <resona/ui.h>

#include "dsp.h"
#include "ui.h"

namespace {

struct State {
    Dsp dsp;
    resona_parameter_inbox changes;
    Screen screen;
};

void init(void *s, const resona_host *host)
{
    State *st = static_cast<State *>(s);
    st->changes = {};
    void *psram_mem = nullptr;
    uint32_t psram_bytes = 0u;
    constexpr uint32_t kHostMemEnd = static_cast<uint32_t>(offsetof(resona_host, memory) + sizeof(host->memory));
    if (host && host->struct_size >= kHostMemEnd && host->memory) {
        if (const resona_buffer *b = resona_buffer_find(host->memory, 1u)) {
            psram_mem = b->data;
            psram_bytes = b->bytes;
        }
    }
    dsp_init(st->dsp, host ? static_cast<float>(host->sample_rate) : 48000.0f, psram_mem, psram_bytes);
    screen_init(st->screen, "ITG BOMBDROP");
    for (uint32_t i = 0; i < P_COUNT; ++i) {
        dsp_param(st->dsp, i, kParams[i].def);
    }
}

void reset(void *s)
{
    dsp_reset(static_cast<State *>(s)->dsp);
}

void set_param(void *s, uint32_t index, float value)
{
    State *st = static_cast<State *>(s);
    if (index < P_COUNT) {
        resona_parameter_publish(&st->changes, index, value);
        screen_set(st->screen, index, value);
    }
}

void process(void *s, const float *const *inputs, float *const *outputs, uint32_t frames)
{
    const float *in = inputs[0];
    float *out = outputs[0];
    if (!in || !out || !frames) return;
    State *st = static_cast<State *>(s);
    float values[RESONA_PARAMETER_INBOX_CAPACITY];
    const uint32_t pending = resona_parameter_consume(&st->changes, values);
    if (pending) {
        for (uint32_t i = 0; i < P_COUNT; ++i) {
            if (pending & (1u << i)) dsp_param(st->dsp, i, values[i]);
        }
    }
    dsp_process(st->dsp, in, out, frames);
}

void ui_draw(void *s, const resona_ui *ui)
{
    const State *st = static_cast<const State *>(s);
    screen_draw(st->screen, ui);
}

void on_event(void *s, const resona_event *e)
{
    if (!e) return;
    State *st = static_cast<State *>(s);
    screen_tick(st->screen);
    const int changed = screen_event(st->screen, *e);
    if (changed >= 0) {
        resona_parameter_publish(&st->changes,
                                 static_cast<uint32_t>(changed),
                                 screen_value(st->screen, static_cast<uint32_t>(changed)));
    }
}

float get_param(const void *s, uint32_t index)
{
    const State *st = static_cast<const State *>(s);
    return index < P_COUNT ? screen_value(st->screen, index) : 0.0f;
}

static const resona_buffer_request kMemoryRequests[] = {
    { 1u, RESONA_MEMORY_PSRAM, BombDropDsp::kPsramBytes, 128u },
};

static const resona_memory_profile kMemoryProfile = {
    RESONA_MEMORY_VERSION,
    sizeof(resona_memory_profile),
    1u,
    kMemoryRequests,
};

extern const resona_module kModule = {
    RESONA_MODULE_ABI, sizeof(resona_module),
    "org.itg.bombdrop-dsp", "ITG BOMBDROP DSP", "0.1.0",
    RESONA_LAYOUT_MONO, RESONA_RATE_48000,
    sizeof(State), P_COUNT, kParams, kParamExt,
    init, reset, set_param, process, ui_draw, on_event, get_param,
    nullptr,
    &kMemoryProfile,
    RESONA_MEMORY_FAST,
    nullptr,
};

}  // namespace

extern "C" RESONA_EXPORT const resona_module *resona_module_get(void)
{
    return &kModule;
}
