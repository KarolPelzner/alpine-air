/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 Karol Pelzner, Alpine Systems
 *
 * Byte-stream parser for the Hi-Link HLK-LD2410C serial protocol.
 * Hardware independent (unit-tested on a PC, see test/).
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define LD2410_MAX_PAYLOAD 64

typedef enum {
    LD2410_FRAME_NONE = 0,
    LD2410_FRAME_DATA,      /* periodic target report (header F4 F3 F2 F1) */
    LD2410_FRAME_ACK,       /* reply to a command      (header FD FC FB FA) */
} ld2410_frame_t;

typedef struct {
    uint8_t state;          /* 0 header, 1 length, 2 payload, 3 footer */
    uint8_t idx;
    uint8_t kind;
    uint16_t len;
    uint8_t payload[LD2410_MAX_PAYLOAD];
} ld2410_parser_t;

typedef struct {
    bool moving;
    bool stationary;
    uint16_t moving_distance_cm;
    uint8_t moving_energy;
    uint16_t stationary_distance_cm;
    uint8_t stationary_energy;
    uint16_t detection_distance_cm;
} ld2410_target_t;

void ld2410_parser_reset(ld2410_parser_t *p);
/* Feed one received byte. Returns the frame type when a frame just completed;
 * its payload is then in p->payload[0 .. p->len-1]. */
ld2410_frame_t ld2410_parser_feed(ld2410_parser_t *p, uint8_t byte);
/* Decode the payload of a data frame. Returns false if it is not a target report. */
bool ld2410_decode_target(const uint8_t *payload, size_t len, ld2410_target_t *out);
/* Build a command frame. Returns the frame length (0 if buf is too small). */
size_t ld2410_build_command(uint16_t command, const uint8_t *value, size_t value_len,
                            uint8_t *buf, size_t buf_size);

#define LD2410_CMD_ENABLE_CONFIG 0x00FF
#define LD2410_CMD_END_CONFIG    0x00FE
#define LD2410_CMD_READ_FIRMWARE 0x00A0

#ifdef __cplusplus
}
#endif
