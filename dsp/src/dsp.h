// dsp.h: state and entry points for ITG BOMBDROP DSP.
#ifndef DSP_H
#define DSP_H

#include <stdint.h>
#include "params.h"
#include "BombDropDsp.hpp"

struct Dsp {
    BombDropDsp core;
};

void dsp_init(Dsp &d, float sample_rate = 48000.0f, void *psram_mem = nullptr, uint32_t psram_bytes = 0u);
void dsp_reset(Dsp &d);
void dsp_param(Dsp &d, uint32_t index, float value);
void dsp_process(Dsp &d, const float *in, float *out, uint32_t frames);

#endif
