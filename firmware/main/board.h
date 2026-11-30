/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 Karol Pelzner, Alpine Systems
 *
 * Pin map of the Alpine Air board, revision 0.16 (ESP32-C6 Super Mini).
 * Taken from the schematic (hardware/AlpineAir.kicad_sch, sheet 3 "MCU").
 */
#pragma once

#define BOARD_NAME              "Alpine Air rev 0.16"

/* Shared sensor I2C bus. Pull-ups R12 / R13 (4.7 k) are on the board. */
#define BOARD_PIN_I2C_SDA       2
#define BOARD_PIN_I2C_SCL       3
#define BOARD_I2C_FREQ_HZ       100000      /* SEN6x allows 100 kHz at most */

/* I2S microphone: ICS-43434 (U8) or INMP441 module (J8), left channel.
 * R14 (100 k) pulls SD low, so an empty position reads all zeros. */
#define BOARD_PIN_I2S_BCLK      4
#define BOARD_PIN_I2S_WS        5
#define BOARD_PIN_I2S_SD        0

/* HLK-LD2410C radar on socket J9 */
#define BOARD_PIN_RADAR_RX      1           /* MCU RX <- radar TX; R16 (100 k) pull-up */
#define BOARD_PIN_RADAR_TX      7           /* MCU TX -> radar RX */
#define BOARD_PIN_RADAR_OUT     19          /* radar OUT through R15 (1 k); high = presence */
#define BOARD_RADAR_BAUD        256000      /* factory default of the LD2410C */

/* User interface */
#define BOARD_PIN_LED_DATA      14          /* WS2812B-2020 (D2) */
#define BOARD_PIN_BUZZER        20          /* PWM -> Q1 -> passive buzzer BZ1 */
#define BOARD_PIN_BUTTON        18          /* SW1 to GND; R20 (10 k) pull-up, C23 (100 nF) */

/* I2C addresses */
#define BOARD_ADDR_SEN6X        0x6B
#define BOARD_ADDR_SCD4X        0x62
#define BOARD_ADDR_SHT4X        0x44
#define BOARD_ADDR_BMX280       0x76        /* SDO tied to GND on the board and on J12 */
#define BOARD_ADDR_BMX280_ALT   0x77        /* a module plugged into one of the spare I2C headers */

/* Not used by this firmware: IO6 (spare), IO16 / IO17 (UART0 console on J6),
 * IO8 / IO9 / IO15 (RGB LED, BOOT button and LED on the Super Mini itself). */
