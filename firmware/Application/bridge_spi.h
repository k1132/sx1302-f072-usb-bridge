/*!
 * \file      bridge_spi.h
 * \brief     SPI1 transport towards SX1302 / SX1261 and REQ_MULTIPLE_SPI execution.
 */

#ifndef BRIDGE_SPI_H
#define BRIDGE_SPI_H

#include <stdint.h>
#include "stm32f0xx_hal.h"

/* SPI status codes as expected by the host (loragw_mcu.h, e_spi_status) */
#define SPI_STATUS_OK           0u
#define SPI_STATUS_FAIL         1u
#define SPI_STATUS_WRONG_PARAM  2u
#define SPI_STATUS_TIMEOUT      3u

/* SPI sub-frame order types */
#define SPI_ORDER_READ_WRITE    1u
#define SPI_ORDER_RMW           2u

/* SPI sub-frame targets */
#define SPI_IDX_SX1302          0u
#define SPI_IDX_SX1261          1u

extern SPI_HandleTypeDef hspi1;

/* Configure PA5/PA6/PA7 as SPI1 AF0 and set up the peripheral (6 MHz, mode 0). */
void bridge_spi_init( void );

/* Execute one REQ_MULTIPLE_SPI payload.
 * in      : request sub-frames, concatenated
 * out     : ACK sub-frames, concatenated (no frame header)
 * len     : payload length in bytes
 * returns : number of bytes written to out */
uint16_t bridge_spi_multiple( const uint8_t *in, uint8_t *out, uint16_t len );

#endif /* BRIDGE_SPI_H */