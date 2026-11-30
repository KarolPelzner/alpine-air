/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 Karol Pelzner, Alpine Systems
 *
 * Hi-Link HLK-LD2410C presence radar on socket J9 (UART, 256000 baud).
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef void (*ld2410_presence_cb_t)(bool present);

/* Open the UART and look for the radar. Returns false (and releases the UART)
 * when nothing answers. The callback runs in the radar task whenever the
 * presence state changes. */
bool ld2410_init(ld2410_presence_cb_t on_change);

bool ld2410_present(void);
/* Distance of the nearest target in cm, 0 if none. */
uint16_t ld2410_distance_cm(void);
/* False if the radar has gone silent for more than 3 s. */
bool ld2410_healthy(void);
