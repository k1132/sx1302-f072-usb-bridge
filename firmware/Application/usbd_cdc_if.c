/*!
 * \file      usbd_cdc_if.c
 * \brief     USB CDC interface for the SX1302 USB-SPI bridge.
 *
 * Differences vs the CANable reference firmware this file came from:
 *  - incoming packets are handed straight to bridge_proto_rx(), so the
 *    per-packet ring buffer is gone: one 64-byte endpoint buffer is enough,
 *  - outgoing frames are transmitted in place from bridge_proto's tx buffer,
 *    which is required for 4 KB ACKs and saves another copy,
 *  - the line coding is fixed at 115200 8N1 (the host ignores it anyway).
 */

#include "usbd_cdc_if.h"
#include "bridge_proto.h"

extern USBD_HandleTypeDef hUsbDeviceFS;

/* Single OUT endpoint buffer. bridge_proto_rx() consumes the bytes
 * immediately and copies them into its own frame buffer, so the next packet
 * can be armed right away. */
static uint8_t cdc_rx_buffer[CDC_DATA_FS_MAX_PACKET_SIZE];

/* Private prototypes */
static int8_t CDC_Init_FS( void );
static int8_t CDC_DeInit_FS( void );
static int8_t CDC_Control_FS( uint8_t cmd, uint8_t *pbuf, uint16_t length );
static int8_t CDC_Receive_FS( uint8_t *pbuf, uint32_t *Len );

USBD_CDC_ItfTypeDef USBD_Interface_fops_FS = {
    CDC_Init_FS,
    CDC_DeInit_FS,
    CDC_Control_FS,
    CDC_Receive_FS,
};

static int8_t CDC_Init_FS( void )
{
    /* The TX buffer is always supplied per transfer, nothing to preset here. */
    USBD_CDC_SetRxBuffer( &hUsbDeviceFS, cdc_rx_buffer );
    return USBD_OK;
}

static int8_t CDC_DeInit_FS( void )
{
    return USBD_OK;
}

static int8_t CDC_Control_FS( uint8_t cmd, uint8_t *pbuf, uint16_t length )
{
    ( void ) length;

    switch( cmd )
    {
    case CDC_SET_LINE_CODING:
        break;

    case CDC_GET_LINE_CODING:
        pbuf[0] = 0x00; /* 115200 baud, little endian */
        pbuf[1] = 0xC2;
        pbuf[2] = 0x01;
        pbuf[3] = 0x00;
        pbuf[4] = 0;  /* one stop bit */
        pbuf[5] = 0;  /* no parity */
        pbuf[6] = 8;  /* 8 data bits */
        break;

    case CDC_SEND_ENCAPSULATED_COMMAND:
    case CDC_GET_ENCAPSULATED_RESPONSE:
    case CDC_SET_COMM_FEATURE:
    case CDC_GET_COMM_FEATURE:
    case CDC_CLEAR_COMM_FEATURE:
    case CDC_SET_CONTROL_LINE_STATE:
    case CDC_SEND_BREAK:
    default:
        break;
    }

    return USBD_OK;
}

static int8_t CDC_Receive_FS( uint8_t *Buf, uint32_t *Len )
{
    /* Bytes are buffered and a complete frame is flagged; the SPI work is
     * done later from the main loop, never inside the USB interrupt. */
    bridge_proto_rx( Buf, ( uint16_t )( *Len ) );

    USBD_CDC_SetRxBuffer( &hUsbDeviceFS, Buf );
    USBD_CDC_ReceivePacket( &hUsbDeviceFS );

    return USBD_OK;
}

uint8_t CDC_Transmit_FS( uint8_t *Buf, uint16_t Len )
{
    USBD_CDC_HandleTypeDef *hcdc = ( USBD_CDC_HandleTypeDef * ) hUsbDeviceFS.pClassData;

    if( hcdc == NULL )
    {
        return USBD_FAIL;
    }

    if( hcdc->TxState != 0u )
    {
        return USBD_BUSY;
    }

    USBD_CDC_SetTxBuffer( &hUsbDeviceFS, Buf, Len );
    return USBD_CDC_TransmitPacket( &hUsbDeviceFS );
}

uint8_t bridge_usb_tx_busy( void )
{
    USBD_CDC_HandleTypeDef *hcdc = ( USBD_CDC_HandleTypeDef * ) hUsbDeviceFS.pClassData;

    if( hcdc == NULL )
    {
        return 0u;
    }

    return ( hcdc->TxState != 0u ) ? 1u : 0u;
}