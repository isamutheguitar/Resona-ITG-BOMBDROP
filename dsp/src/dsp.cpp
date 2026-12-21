// dsp.cpp: bridges Resona module lifecycle to BombDropDsp engine.
#include "dsp.h"

void dsp_init(Dsp &d, float sample_rate, void *psram_mem, uint32_t psram_bytes)
{
    d.core.init(sample_rate, psram_mem, psram_bytes);
}

void dsp_reset(Dsp &d)
{
    d.core.reset();
}

void dsp_param(Dsp &d, uint32_t index, float value)
{
    d.core.set_param(index, value);
}

void dsp_process(Dsp &d, const float *in, float *out, uint32_t frames)
{
    d.core.process(in, out, frames);
}
