// params.h: parameters for ITG BOMBDROP DSP (org.itg.bombdrop-dsp).
#ifndef PARAMS_H
#define PARAMS_H

#include <stdint.h>
#include <resona/module.h>

enum Param : uint32_t {
    P_DROP_ON = 0,
    P_DROP_STEP = 1,
    P_DIVE = 2,
    P_COUNT = 3,
};

enum DropStep : uint32_t {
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

static const char *const kDropOnChoices[2] = {"OFF", "ON"};
static const char *const kDropChoices[DROP_COUNT] = {
    "-1", "-2", "-3", "-4", "-5", "-6", "-7", "OCT"
};

static constexpr float kDropSemitones[DROP_COUNT] = {
    -1.0f, -2.0f, -3.0f, -4.0f, -5.0f, -6.0f, -7.0f, -12.0f
};

// name (<= 12 chars), min, max, default, unit
const resona_param kParams[P_COUNT] = {
    {"DROP",      0.0f,   1.0f, 1.0f, ""},
    {"DROP STEP", 0.0f,   7.0f, 2.0f, ""},
    {"DIVE",      0.0f, 127.0f, 0.0f, ""},
};

const resona_param_ext kParamExt[P_COUNT] = {
    {RESONA_PARAM_CHOICE | RESONA_PARAM_STEPPED, 1.0f, 2u, kDropOnChoices},
    {RESONA_PARAM_CHOICE | RESONA_PARAM_STEPPED, 1.0f, DROP_COUNT, kDropChoices},
    {0u, 0.0f, 0u, nullptr},
};

#endif
