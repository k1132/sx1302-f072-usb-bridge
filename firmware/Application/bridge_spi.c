/*!
 * \file      bridge_spi.c
 * \brief     SPI1 transport and REQ_MULTIPLE_SPI execution.
 *
 * Frame layout on the wire (unchanged from the Semtech reference):
 *   byte0 : target (0x00 SX1302, 0x01 SX1261)
 *   byte1 : access | addr[14:8]   (0x80 = write, 0x00 = read)
 *   byte2 : addr[7:0]
 *   byte3+: data
 *
 * REQ_MULTIPLE_SPI sub-frame request:  [index][type][payload...]
 *   type 0x01 READ_WRITE : target(1) size(2) data(size)
 *   type 0x02 RMW        : addr(2) mask(1) value(1)
 * ACK sub-frame:                       [index][type][status][...]
 *   READ_WRITE : status(1) size(2) data(size)
 *   RMW        : status(1) value_before(1) value_after(1)
 */

#include "bridge_spi.h"
#include "bridge_config.h"
#include "bridge_gpio.h"

#define SX1302_READ_ACCESS   0x00u
#define SX1302_WRITE_ACCESS  0x80u
#define RMW_ACK_DATA_LEN     2u

SPI_HandleTypeDef hspi1;

/* -------------------------------------------------------------------------- */
/* Chip select helpers                                                         */
/* -------------------------------------------------------------------------- */

static void cs_select( uint8_t target )
{
    if( target == SPI_IDX_SX1302 )
    {
        HAL_GPIO_WritePin( SX1302_CS_GPIO_Port, SX1302_CS_Pin, GPIO_PIN_RESET );
    }
    else
    {
        HAL_GPIO_WritePin( SX1261_CS_GPIO_Port, SX1261_CS_Pin, GPIO_PIN_RESET );
    }
}

static void cs_release( uint8_t target )
{
    if( target == SPI_IDX_SX1302 )
    {
        HAL_GPIO_WritePin( SX1302_CS_GPIO_Port, SX1302_CS_Pin, GPIO_PIN_SET );
    }
    else
    {
        HAL_GPIO_WritePin( SX1261_CS_GPIO_Port, SX1261_CS_Pin, GPIO_PIN_SET );
    }
}

/* -------------------------------------------------------------------------- */
/* Low level transfers                                                         */
/* -------------------------------------------------------------------------- */

/* One full-duplex SPI burst, byte at a time.
 *
 * IMPORTANT - do NOT switch this back to HAL_SPI_TransmitReceive():
 * the HAL shipped with this project clocks *two bytes at a time* even in
 * 8-bit mode whenever more than one byte is left:
 *     *(__IO uint16_t *)&DR = *((uint16_t *)pTxBuffPtr);
 *     *((uint16_t *)pRxBuffPtr) = (uint16_t)hspi->Instance->DR;
 * That requires both buffers to be 2-byte aligned. On the Cortex-M4 of the
 * Semtech reference board (STM32L412) an unaligned halfword access is handled
 * in hardware, so nobody noticed. On a Cortex-M0 it is a HardFault, and our
 * pointers are always odd by construction: the MULTIPLE_SPI payload starts at
 * payload+5 ([index][type][target][size_hi][size_lo]) and the ACK data lands
 * at tx_msg_buffer+7. A byte loop is alignment agnostic and costs nothing at
 * 6 MHz. */
static uint8_t spi_transfer( uint8_t target, const uint8_t *tx, uint8_t *rx, uint16_t len )
{
    uint16_t i;
    uint32_t start;
    uint8_t  in_byte;

    if( len == 0u )
    {
        return SPI_STATUS_OK;
    }

    /* SX1261 asserts BUSY while it is still shifting internally: talking to it
     * then returns garbage. Wait up to 4 ms, like the reference bridge. */
    if( target == SPI_IDX_SX1261 )
    {
        start = HAL_GetTick( );

        while( HAL_GPIO_ReadPin( SX1261_BUSY_GPIO_Port, SX1261_BUSY_Pin ) == GPIO_PIN_SET )
        {
            if( ( HAL_GetTick( ) - start ) >= BRIDGE_SX1261_BUSY_TIMEOUT_MS )
            {
                return SPI_STATUS_TIMEOUT;
            }
        }
    }

    cs_select( target );

    /* The peripheral must be enabled; HAL_SPI_Init() leaves SPE cleared. */
    SPI1->CR1 |= SPI_CR1_SPE;

    for( i = 0u; i < len; i++ )
    {
        start = HAL_GetTick( );
        while( ( SPI1->SR & SPI_SR_TXE ) == 0u )
        {
            if( ( HAL_GetTick( ) - start ) >= BRIDGE_SPI_TIMEOUT_MS )
            {
                cs_release( target );
                return SPI_STATUS_TIMEOUT;
            }
        }
        *( volatile uint8_t * )&SPI1->DR = tx[i];

        start = HAL_GetTick( );
        while( ( SPI1->SR & SPI_SR_RXNE ) == 0u )
        {
            if( ( HAL_GetTick( ) - start ) >= BRIDGE_SPI_TIMEOUT_MS )
            {
                cs_release( target );
                return SPI_STATUS_TIMEOUT;
            }
        }
        /* One single read of DR: it both returns the byte and clears RXNE */
        in_byte = *( volatile uint8_t * )&SPI1->DR;
        if( rx != NULL )
        {
            rx[i] = in_byte;
        }
    }

    /* Let the last bit leave the shifter before dropping CS */
    start = HAL_GetTick( );
    while( ( SPI1->SR & SPI_SR_BSY ) != 0u )
    {
        if( ( HAL_GetTick( ) - start ) >= BRIDGE_SPI_TIMEOUT_MS )
        {
            break;
        }
    }

    cs_release( target );
    return SPI_STATUS_OK;
}

static uint8_t read_modify_write( uint16_t addr, uint8_t mask, uint8_t value, uint8_t *data_out )
{
    uint8_t buf[5];

    /* Read current value: 5 bytes (target, addr, dummy, dummy), the register
     * content is clocked back during the last byte. */
    buf[0] = ( uint8_t ) SPI_IDX_SX1302;
    buf[1] = SX1302_READ_ACCESS | ( ( addr >> 8 ) & 0x7Fu );
    buf[2] = ( uint8_t )( addr & 0xFFu );
    buf[3] = 0x00u;
    buf[4] = 0x00u;

    if( spi_transfer( SPI_IDX_SX1302, buf, buf, 5 ) != SPI_STATUS_OK )
    {
        return SPI_STATUS_FAIL;
    }

    *data_out = buf[4];

    /* Write back (value & ~mask) | new */
    buf[0] = ( uint8_t ) SPI_IDX_SX1302;
    buf[1] = SX1302_WRITE_ACCESS | ( ( addr >> 8 ) & 0x7Fu );
    buf[2] = ( uint8_t )( addr & 0xFFu );
    buf[3] = ( uint8_t )( ( *data_out & ( uint8_t ) ~mask ) | value );

    *( data_out + 1 ) = buf[3];

    if( spi_transfer( SPI_IDX_SX1302, buf, buf, 4 ) != SPI_STATUS_OK )
    {
        return SPI_STATUS_FAIL;
    }

    return SPI_STATUS_OK;
}

/* -------------------------------------------------------------------------- */
/* Public functions                                                            */
/* -------------------------------------------------------------------------- */

void bridge_spi_init( void )
{
    GPIO_InitTypeDef g = { 0 };

    __HAL_RCC_GPIOA_CLK_ENABLE( );
    __HAL_RCC_SPI1_CLK_ENABLE( );

    g.Pin       = BRIDGE_SPI_SCK_Pin | BRIDGE_SPI_MISO_Pin | BRIDGE_SPI_MOSI_Pin;
    g.Mode      = GPIO_MODE_AF_PP;
    g.Pull      = GPIO_NOPULL;
    g.Speed     = GPIO_SPEED_FREQ_HIGH;
    g.Alternate = BRIDGE_SPI_AF;
    HAL_GPIO_Init( BRIDGE_SPI_GPIO_Port, &g );

    hspi1.Instance               = SPI1;
    hspi1.Init.Mode              = SPI_MODE_MASTER;
    hspi1.Init.Direction         = SPI_DIRECTION_2LINES;
    hspi1.Init.DataSize          = SPI_DATASIZE_8BIT;
    hspi1.Init.CLKPolarity       = SPI_POLARITY_LOW;
    hspi1.Init.CLKPhase          = SPI_PHASE_1EDGE;
    hspi1.Init.NSS               = SPI_NSS_SOFT;
    hspi1.Init.BaudRatePrescaler = BRIDGE_SPI_PRESCALER;
    hspi1.Init.FirstBit          = SPI_FIRSTBIT_MSB;
    hspi1.Init.TIMode            = SPI_TIMODE_DISABLE;
    hspi1.Init.CRCCalculation    = SPI_CRCCALCULATION_DISABLE;
    hspi1.Init.CRCPolynomial     = 7;
    hspi1.Init.CRCLength         = SPI_CRC_LENGTH_DATASIZE;
    hspi1.Init.NSSPMode          = SPI_NSS_PULSE_DISABLE;

    if( HAL_SPI_Init( &hspi1 ) != HAL_OK )
    {
        while( 1 )
        {
        }
    }
}

/* -------------------------------------------------------------------------- */
/* Radio activity detection (status LED)                                      */
/*                                                                            */
/* The bridge is a byte pipe, but libloragw touches two memory windows only    */
/* when a frame actually moves, and everything else in steady state is a       */
/* handful of byte-wide register accesses:                                    */
/*                                                                            */
/*   uplink   : rx_buffer_fetch() polls the 2-byte FIFO length first and only  */
/*              does lgw_mem_rb(0x4000, buf, buffer_size) when it is non-zero. */
/*              Smallest complete packet is 9 head + 14 tail = 23 bytes, so    */
/*              the read is always a big burst on address 0x4000.             */
/*   downlink : lgw_mem_wb(0x5300 for chain A / 0x5500 for chain B,           */
/*              payload, size) - a burst write whose length is the frame       */
/*              length.                                                       */
/*                                                                            */
/* Both are address+size patterns, so no protocol change and no host support   */
/* is needed. Thresholds leave margin against the 1-3 byte register traffic.   */
/* -------------------------------------------------------------------------- */

#define RX_BUFFER_MEM_BASE      0x4000u
#define TX_BUFFER_MEM_CHAIN_A   0x5300u
#define TX_BUFFER_MEM_CHAIN_B   0x5500u
#define LED_RX_MIN_BYTES        20u   /* 9 + 14 metadata, payload excluded */
#define LED_TX_MIN_BYTES        8u    /* smallest downlink worth reporting */

/* req points at the SPI bytes: [target][access|addr_hi][addr_lo][data...] */
static void note_radio_activity( const uint8_t *req, uint16_t size )
{
    uint16_t addr;
    uint16_t data_len;

    if( ( req[0] != SPI_IDX_SX1302 ) || ( size < 4u ) )
    {
        return;
    }

    addr = ( uint16_t )( ( ( req[1] & 0x7Fu ) << 8 ) | req[2] );

    if( ( req[1] & SX1302_WRITE_ACCESS ) == 0u )
    {
        /* Read: three header bytes plus one dummy clocked back. */
        data_len = ( uint16_t )( size - 4u );

        if( ( addr == RX_BUFFER_MEM_BASE ) && ( data_len >= LED_RX_MIN_BYTES ) )
        {
            bridge_led_on_rx( );
        }
    }
    else
    {
        data_len = ( uint16_t )( size - 3u );

        if( ( ( addr == TX_BUFFER_MEM_CHAIN_A ) || ( addr == TX_BUFFER_MEM_CHAIN_B ) )
            && ( data_len >= LED_TX_MIN_BYTES ) )
        {
            bridge_led_on_tx( );
        }
    }
}

uint16_t bridge_spi_multiple( const uint8_t *in, uint8_t *out, uint16_t len )
{
    const uint8_t *in_ptr  = in;
    uint8_t       *out_ptr = out;
    uint8_t        order;
    uint8_t        status;

    if( ( len == 0u ) || ( len >= MAX_SPI_COMMAND ) )
    {
        return 0u;
    }

    while( ( uint16_t )( in_ptr - in ) < len )
    {
        /* Copy request index */
        *out_ptr++ = *in_ptr++;

        /* Copy request type */
        order      = *in_ptr++;
        *out_ptr++ = order;

        if( order == SPI_ORDER_RMW )
        {
            uint16_t addr  = ( uint16_t )( ( *in_ptr ) << 8 );
            uint8_t  mask;
            uint8_t  value;

            in_ptr++;
            addr += *in_ptr++;
            mask  = *in_ptr++;
            value = *in_ptr++;

            status = read_modify_write( addr, mask, value, out_ptr + 1 );

            *out_ptr++ = status;

            if( status == SPI_STATUS_OK )
            {
                out_ptr += RMW_ACK_DATA_LEN;
            }
        }
        else if( order == SPI_ORDER_READ_WRITE )
        {
            uint8_t  target = *in_ptr++;
            uint16_t size   = ( uint16_t )( ( *in_ptr ) << 8 );

            /* NOTE: *in_ptr++ inside "+=" would dereference the SAME byte again
             * (post-increment binds to the pointer, not the whole statement) and
             * the LSB would never be consumed. Advance explicitly. */
            in_ptr++;
            size += *in_ptr++;

            /* Guard against a malformed frame running past the end */
            if( ( uint16_t )( in_ptr - in ) + size > len )
            {
                *out_ptr++ = SPI_STATUS_WRONG_PARAM;
                break;
            }

            if( target > SPI_IDX_SX1261 )
            {
                status = SPI_STATUS_WRONG_PARAM;
            }
            else
            {
                /* Request payload stays in the RX buffer, the clocked-back bytes
                 * land directly at [status][len_hi][len_lo] + 3, which is where
                 * the host expects the data. */
                status = spi_transfer( target, in_ptr, out_ptr + 3, size );

                if( ( status == SPI_STATUS_OK ) && ( size >= 4u ) )
                {
                    note_radio_activity( in_ptr, size );
                }
            }

            if( status != SPI_STATUS_OK )
            {
                size = 0u;
            }

            *out_ptr++ = status;
            *out_ptr++ = ( uint8_t )( size >> 8 );
            *out_ptr++ = ( uint8_t )( size & 0xFFu );

            in_ptr += size;
            out_ptr += size;
        }
        else
        {
            *out_ptr++ = SPI_STATUS_WRONG_PARAM;
            break;
        }
    }

    return ( uint16_t )( out_ptr - out );
}