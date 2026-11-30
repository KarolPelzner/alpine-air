/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 Karol Pelzner, Alpine Systems
 */
#include "ld2410_parser.h"

#include <string.h>

static const uint8_t k_hdr_data[4] = { 0xF4, 0xF3, 0xF2, 0xF1 };
static const uint8_t k_ftr_data[4] = { 0xF8, 0xF7, 0xF6, 0xF5 };
static const uint8_t k_hdr_cmd[4] = { 0xFD, 0xFC, 0xFB, 0xFA };
static const uint8_t k_ftr_cmd[4] = { 0x04, 0x03, 0x02, 0x01 };

void ld2410_parser_reset(ld2410_parser_t *p)
{
    memset(p, 0, sizeof(*p));
}

ld2410_frame_t ld2410_parser_feed(ld2410_parser_t *p, uint8_t byte)
{
    switch (p->state) {
    case 0: /* header */
        if (p->idx == 0) {
            if (byte == k_hdr_data[0]) {
                p->kind = LD2410_FRAME_DATA;
                p->idx = 1;
            } else if (byte == k_hdr_cmd[0]) {
                p->kind = LD2410_FRAME_ACK;
                p->idx = 1;
            }
        } else {
            const uint8_t *hdr = (p->kind == LD2410_FRAME_DATA) ? k_hdr_data : k_hdr_cmd;
            if (byte == hdr[p->idx]) {
                if (++p->idx == 4) {
                    p->state = 1;
                    p->idx = 0;
                    p->len = 0;
                }
            } else {
                p->idx = 0;
                /* the mismatching byte may itself start a new header */
                return ld2410_parser_feed(p, byte) /* at most one level deep */;
            }
        }
        break;
    case 1: /* length, little endian */
        p->len |= (uint16_t)(byte << (8 * p->idx));
        if (++p->idx == 2) {
            if (p->len == 0 || p->len > LD2410_MAX_PAYLOAD) {
                ld2410_parser_reset(p);
            } else {
                p->state = 2;
                p->idx = 0;
            }
        }
        break;
    case 2: /* payload */
        p->payload[p->idx++] = byte;
        if (p->idx == p->len) {
            p->state = 3;
            p->idx = 0;
        }
        break;
    default: { /* footer */
        const uint8_t *ftr = (p->kind == LD2410_FRAME_DATA) ? k_ftr_data : k_ftr_cmd;
        if (byte != ftr[p->idx]) {
            ld2410_parser_reset(p);
            break;
        }
        if (++p->idx == 4) {
            ld2410_frame_t kind = (ld2410_frame_t)p->kind;
            p->state = 0;
            p->idx = 0;
            return kind;
        }
        break;
    }
    }
    return LD2410_FRAME_NONE;
}

bool ld2410_decode_target(const uint8_t *d, size_t len, ld2410_target_t *out)
{
    /* type (0x02 basic, 0x01 engineering), 0xAA, state, moving distance (2),
     * moving energy, stationary distance (2), stationary energy,
     * detection distance (2), ... , 0x55, 0x00 */
    if (len < 13 || (d[0] != 0x02 && d[0] != 0x01) || d[1] != 0xAA) {
        return false;
    }
    if (d[len - 2] != 0x55) {
        return false;
    }
    out->moving = (d[2] & 0x01) != 0;
    out->stationary = (d[2] & 0x02) != 0;
    out->moving_distance_cm = (uint16_t)(d[3] | (d[4] << 8));
    out->moving_energy = d[5];
    out->stationary_distance_cm = (uint16_t)(d[6] | (d[7] << 8));
    out->stationary_energy = d[8];
    out->detection_distance_cm = (uint16_t)(d[9] | (d[10] << 8));
    return true;
}

size_t ld2410_build_command(uint16_t command, const uint8_t *value, size_t value_len,
                            uint8_t *buf, size_t buf_size)
{
    size_t total = 4 + 2 + 2 + value_len + 4;
    if (buf_size < total) {
        return 0;
    }
    uint16_t len = (uint16_t)(2 + value_len);
    memcpy(buf, k_hdr_cmd, 4);
    buf[4] = (uint8_t)(len & 0xFF);
    buf[5] = (uint8_t)(len >> 8);
    buf[6] = (uint8_t)(command & 0xFF);
    buf[7] = (uint8_t)(command >> 8);
    if (value_len > 0) {
        memcpy(buf + 8, value, value_len);
    }
    memcpy(buf + 8 + value_len, k_ftr_cmd, 4);
    return total;
}
