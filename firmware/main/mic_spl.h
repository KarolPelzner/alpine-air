/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 Karol Pelzner, Alpine Systems
 *
 * Sound level from the I2S microphone (ICS-43434 on U8 or an INMP441 module
 * on J8): A-weighted equivalent level, LAeq, in dB(A).
 */
#pragma once

#include <stdbool.h>

/* Start I2S, check that a microphone is delivering data and, if so, start the
 * measuring task. Returns false (and releases I2S) when no microphone answers. */
bool mic_spl_init(void);

/* LAeq since the previous call. Returns false if less than 0.5 s was collected. */
bool mic_spl_take_laeq(float *laeq_dba);
