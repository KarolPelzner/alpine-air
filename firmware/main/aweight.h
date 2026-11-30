/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 Karol Pelzner, Alpine Systems
 *
 * Fixed-point A-weighting filter (IEC 61672-1) for 48 kHz audio.
 * No floating point: the ESP32-C6 has no FPU.
 */
#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define AWEIGHT_SAMPLE_RATE_HZ 48000
#define AWEIGHT_SECTIONS       3
/* Input samples are 24-bit signed. They are shifted up by this many bits
 * inside the filter to keep round-off noise far below the microphone noise. */
#define AWEIGHT_IN_SHIFT       4
/* Peak value of a full-scale sine at the filter output. */
#define AWEIGHT_FULL_SCALE     ((int64_t)1 << (23 + AWEIGHT_IN_SHIFT))

typedef struct {
    int32_t x1, x2, y1, y2;
    int32_t err;
} aweight_biquad_t;

typedef struct {
    aweight_biquad_t s[AWEIGHT_SECTIONS];
} aweight_t;

void aweight_reset(aweight_t *f);

/* Filter one 24-bit sample. The result is scaled by 2^AWEIGHT_IN_SHIFT. */
int32_t aweight_process(aweight_t *f, int32_t sample24);

#ifdef __cplusplus
}
#endif
