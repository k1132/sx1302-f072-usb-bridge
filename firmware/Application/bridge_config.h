/*!
 * \file      bridge_config.h
 * \brief     Central configuration for the SX1302 USB-SPI bridge on STM32F072.
 *
 *  Target : STM32F072xB (Cortex-M0, 48 MHz, 16 KB SRAM, 128 KB flash)
 *  Host   : sx1302_hal / libloragw, opened as /dev/ttyACM0 (CDC-ACM)
 *
 *  Pin map is identical to the Semtech reference bridge (STM32L412K8),
 *  so the host side needs NO change.
 */

#ifndef BRIDGE_CONFIG_H
#define BRIDGE_CONFIG_H

#include "stm32f0xx_hal.h"

/* -------------------------------------------------------------------------- */
/* Protocol constants                                                          */
/* -------------------------------------------------------------------------- */

/* MUST stay equal to MAX_SIZE_COMMAND in sx1302_hal/libloragw/inc/loragw_mcu.h
 * and to LGW_USB_BURST_CHUNK expectations. Keeping 4200 means the host HAL
 * works unmodified. Bare-metal build fits this in 16 KB (see README budget).
 * If RAM gets tight, lower to 1536 AND patch LGW_USB_BURST_CHUNK to 1532. */
#define MAX_SIZE_COMMAND     4200u
#define MAX_SPI_COMMAND      ( MAX_SIZE_COMMAND - 4u - 1u )

/* Version string reported in ACK_PING. Must match mcu_version_string in
 * loragw_mcu.h ("01.00.00"); the 'V' prefix is added by SOFT_VERSION. */
#define BRIDGE_VERSION       "01.00.00"
#define BRIDGE_SOFT_VERSION  ( "V" BRIDGE_VERSION )

/* 96-bit unique device ID. STM32F0 family: 0x1FFFF7AC (L4 uses 0x1FFF7590). */
#define UID_BASE_ADDR        0x1FFFF7ACu

/* -------------------------------------------------------------------------- */
/* Pin map (same as official L412 bridge)                                      */
/* -------------------------------------------------------------------------- */

/* PA1 - power enable for the radio module, active high, reset value LOW */
#define POWER_EN_Pin              GPIO_PIN_1
#define POWER_EN_GPIO_Port        GPIOA

/* PA2 - SX1302 reset, active LOW, released (HIGH) after init */
#define SX1302_RESET_Pin          GPIO_PIN_2
#define SX1302_RESET_GPIO_Port    GPIOA

/* PA3 - SX1261 busy (input, unused on CN470 boards without LBT) */
#define SX1261_BUSY_Pin           GPIO_PIN_3
#define SX1261_BUSY_GPIO_Port     GPIOA

/* PA4 - SX1302 chip select, software NSS, active LOW */
#define SX1302_CS_Pin             GPIO_PIN_4
#define SX1302_CS_GPIO_Port       GPIOA

/* PA5/PA6/PA7 - SPI1 SCK/MISO/MOSI, AF0 */
#define BRIDGE_SPI_SCK_Pin        GPIO_PIN_5
#define BRIDGE_SPI_MISO_Pin       GPIO_PIN_6
#define BRIDGE_SPI_MOSI_Pin       GPIO_PIN_7
#define BRIDGE_SPI_GPIO_Port      GPIOA
#define BRIDGE_SPI_AF             GPIO_AF0_SPI1

/* PA8 - SX1261 reset, active LOW */
#define SX1261_RESET_Pin          GPIO_PIN_8
#define SX1261_RESET_GPIO_Port    GPIOA

/* PB0 - SX1261 chip select, active LOW */
#define SX1261_CS_Pin             GPIO_PIN_0
#define SX1261_CS_GPIO_Port       GPIOB

/* PB1 - SX1261 DIO1 (input) */
#define SX1261_DIO1_Pin           GPIO_PIN_1
#define SX1261_DIO1_GPIO_Port     GPIOB

/* PB4 - PPS from GNSS (input, unused here) */
#define PPS_Pin                   GPIO_PIN_4
#define PPS_GPIO_Port             GPIOB

/* -------------------------------------------------------------------------- */
/* SPI                                                                         */
/* -------------------------------------------------------------------------- */

/* 48 MHz / 8 = 6 MHz. M302 series is rated 10 MHz max.
 * Change to SPI_BAUDRATEPRESCALER_4 (12 MHz) only after 6 MHz is stable. */
#define BRIDGE_SPI_PRESCALER      SPI_BAUDRATEPRESCALER_8
#define BRIDGE_SPI_TIMEOUT_MS     20u

/* SX1261 holds BUSY high while it is still busy; poll at most this long
 * before failing the sub-frame with SPI_STATUS_TIMEOUT (reference: 4 ms). */
#define BRIDGE_SX1261_BUSY_TIMEOUT_MS   4u

/* -------------------------------------------------------------------------- */
/* Feature switches                                                            */
/* -------------------------------------------------------------------------- */

/* Allow the host to put the MCU into the ST system bootloader (DFU).
 * STM32F072 system memory base = 0x1FFFC800. Set to 0 to disable. */
#define BRIDGE_ENABLE_DFU         1
#define SYSTEM_BOOTLOADER_ADDR    0x1FFFC800u

/* Milliseconds to wait after ACK before reset/DFU jump, so the ACK flushes. */
#define BRIDGE_ACK_FLUSH_MS       200u

#endif /* BRIDGE_CONFIG_H */