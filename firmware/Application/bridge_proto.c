/*!
 * \file      bridge_proto.c
 * \brief     USB CDC framing and command dispatch.
 *
 * Design note: the Semtech reference runs this in a FreeRTOS task, with a
 * 4200-byte stream buffer on each side. Here everything is bare metal:
 *  - the USB interrupt only appends bytes to rx_msg_buffer and raises a flag,
 *  - the main loop executes the command (SPI is slow, never do it in an ISR)
 *    and sends the ACK straight out of tx_msg_buffer.
 * That removes the RTOS and two 4200-byte copies, which is what makes 16 KB
 * of SRAM enough on the F072.
 */

#include <string.h>

#include "bridge_proto.h"
#include "bridge_config.h"
#include "bridge_gpio.h"
#include "bridge_spi.h"

/* Provided by usbd_cdc_if.c */
extern uint8_t CDC_Transmit_FS( uint8_t *Buf, uint16_t Len );
extern uint8_t bridge_usb_tx_busy( void );

/* Provided by usbd_conf.c */
extern PCD_HandleTypeDef hpcd_USB_FS;

/* -------------------------------------------------------------------------- */
/* State                                                                       */
/* -------------------------------------------------------------------------- */

static uint8_t rx_msg_buffer[MAX_SIZE_COMMAND];
static uint8_t tx_msg_buffer[MAX_SIZE_COMMAND];

static volatile uint16_t rx_idx;      /* position inside the current frame */
static volatile uint16_t rx_size;     /* announced payload size */
static volatile uint8_t  rx_cmd;      /* current order id */
static uint8_t           rx_msg_id;   /* random id echoed in the ACK */
static volatile uint8_t  frame_ready;
static volatile uint8_t  frame_bad;
static volatile uint8_t  cmd_busy;    /* main loop is executing a command */

/* -------------------------------------------------------------------------- */
/* Helpers                                                                     */
/* -------------------------------------------------------------------------- */

static void put_u16_msb( uint8_t *p, uint16_t v )
{
    p[0] = ( uint8_t )( v >> 8 );
    p[1] = ( uint8_t )( v & 0xFFu );
}

static void put_u32_msb( uint8_t *p, uint32_t v )
{
    p[0] = ( uint8_t )( v >> 24 );
    p[1] = ( uint8_t )( v >> 16 );
    p[2] = ( uint8_t )( v >> 8 );
    p[3] = ( uint8_t )( v & 0xFFu );
}

/* Wait until the previous transfer has left the endpoint, then send. */
static void send_frame( uint16_t total_len )
{
    uint32_t start = HAL_GetTick( );

    while( ( bridge_usb_tx_busy( ) != 0u ) && ( ( HAL_GetTick( ) - start ) < 50u ) )
    {
    }

    ( void ) CDC_Transmit_FS( tx_msg_buffer, total_len );
}

/* Build the 4-byte header and push the frame out. */
static void prepare_ack( uint8_t cmd_id, uint8_t order_id, uint16_t payload_len )
{
    tx_msg_buffer[CMD_OFFSET_ID]       = cmd_id;
    tx_msg_buffer[CMD_OFFSET_SIZE_MSB] = ( uint8_t )( payload_len >> 8 );
    tx_msg_buffer[CMD_OFFSET_SIZE_LSB] = ( uint8_t )( payload_len & 0xFFu );
    tx_msg_buffer[CMD_OFFSET_CMD]      = order_id;

    send_frame( ( uint16_t )( payload_len + CMD_OFFSET_DATA ) );
}

static void send_cmd_error( uint8_t cmd_id )
{
    prepare_ack( cmd_id, ORDER_ID_CMD_ERROR, CMD_ERROR_SIZE );
}

/* -------------------------------------------------------------------------- */
/* Command handlers                                                            */
/* -------------------------------------------------------------------------- */

static void handle_ping( uint8_t cmd_id, uint16_t payload_len )
{
    if( payload_len != 0u )
    {
        send_cmd_error( cmd_id );
        return;
    }

    uint8_t *p = tx_msg_buffer + CMD_OFFSET_DATA;

    /* 96-bit unique ID, little endian in flash, sent byte by byte */
    memcpy( p, ( const void * ) UID_BASE_ADDR, 12 );
    /* 9 characters, no terminator, exactly like the reference firmware */
    memcpy( p + 12, BRIDGE_SOFT_VERSION, 9 );

    prepare_ack( cmd_id, ORDER_ID_ACK_PING, ACK_PING_SIZE );
}

static void handle_get_status( uint8_t cmd_id, uint16_t payload_len )
{
    if( payload_len != 0u )
    {
        send_cmd_error( cmd_id );
        return;
    }

    uint8_t *p = tx_msg_buffer + CMD_OFFSET_DATA;

    put_u32_msb( p, HAL_GetTick( ) );
    /* No temperature sensor on this board: 0xFFFF means "not available",
     * which is the same convention as the reference bridge. */
    put_u16_msb( p + 4, 0xFFFFu );

    prepare_ack( cmd_id, ORDER_ID_ACK_GET_STATUS, ACK_GET_STATUS_SIZE );
}

static void jump_to_bootloader( void )
{
    typedef void ( *boot_entry_t )( void );

    uint32_t            addr = SYSTEM_BOOTLOADER_ADDR;
    boot_entry_t        entry;
    volatile uint32_t  *vectors = ( volatile uint32_t * ) addr;

    entry = ( boot_entry_t ) vectors[1];

    /* Stop everything that could fire after the jump */
    ( void ) HAL_PCD_DeInit( &hpcd_USB_FS );
    HAL_RCC_DeInit( );
    SysTick->CTRL = 0u;
    SysTick->LOAD = 0u;
    SysTick->VAL  = 0u;
    __disable_irq( );

    /* Cortex-M0 的 SCB 里没有 VTOR 成员，直接写系统寄存器地址 */
*(volatile uint32_t *)0xE000ED08u = addr;
    __set_MSP( vectors[0] );
    entry( );
}

/* -------------------------------------------------------------------------- */
/* Frame decoding                                                              */
/* -------------------------------------------------------------------------- */

static void decode_frame( uint8_t order_id, uint8_t cmd_id, uint8_t *payload, uint16_t payload_len )
{
    uint8_t *out = tx_msg_buffer + CMD_OFFSET_DATA;

    switch( order_id )
    {
    case ORDER_ID_REQ_PING:
        handle_ping( cmd_id, payload_len );
        break;

    case ORDER_ID_REQ_GET_STATUS:
        handle_get_status( cmd_id, payload_len );
        break;

    case ORDER_ID_REQ_BOOTLOADER_MODE:
        if( payload_len != 0u )
        {
            send_cmd_error( cmd_id );
            break;
        }
        prepare_ack( cmd_id, ORDER_ID_ACK_BOOTLOADER_MODE, ACK_BOOTLOADER_SIZE );
#if BRIDGE_ENABLE_DFU
        HAL_Delay( BRIDGE_ACK_FLUSH_MS );
        jump_to_bootloader( );
#endif
        break;

    case ORDER_ID_REQ_RESET:
        if( payload_len != 1u )
        {
            send_cmd_error( cmd_id );
            break;
        }
        out[0] = ( payload[0] == 0u ) ? 0u : 1u; /* 0 = accepted */
        prepare_ack( cmd_id, ORDER_ID_ACK_RESET, ACK_RESET_SIZE );
        if( payload[0] == 0u )
        {
            HAL_Delay( BRIDGE_ACK_FLUSH_MS );
            NVIC_SystemReset( );
        }
        break;

    case ORDER_ID_REQ_WRITE_GPIO:
        if( payload_len != 3u )
        {
            send_cmd_error( cmd_id );
            break;
        }
        out[0] = bridge_gpio_write( payload[0], payload[1], payload[2] ) ? 0u : 1u;
        prepare_ack( cmd_id, ORDER_ID_ACK_WRITE_GPIO, ACK_WRITE_GPIO_SIZE );
        break;

    case ORDER_ID_REQ_MULTIPLE_SPI:
    {
        uint16_t ret_len = bridge_spi_multiple( payload, out, payload_len );
        prepare_ack( cmd_id, ORDER_ID_ACK_MULTIPLE_SPI, ret_len );
        break;
    }

    default:
        send_cmd_error( cmd_id );
        break;
    }
}

/* -------------------------------------------------------------------------- */
/* Public API                                                                  */
/* -------------------------------------------------------------------------- */

void bridge_proto_init( void )
{
    rx_idx      = 0u;
    rx_size     = 0u;
    rx_cmd      = 0u;
    frame_ready = 0u;
    frame_bad   = 0u;
}

void bridge_proto_rx( const uint8_t *data, uint16_t len )
{
    uint16_t i;

    /* The host is strictly request/response: nothing may arrive before the ACK
     * of the previous command is out. If it does, drop the bytes rather than
     * overwriting a completed frame that the main loop has not executed yet. */
    if( ( frame_ready != 0u ) || ( cmd_busy != 0u ) )
    {
        return;
    }

    for( i = 0u; i < len; i++ )
    {
        switch( rx_idx )
        {
        case CMD_OFFSET_ID:
            rx_msg_id = data[i];
            break;

        case CMD_OFFSET_SIZE_MSB:
            rx_size = ( uint16_t )( data[i] << 8 );
            break;

        case CMD_OFFSET_SIZE_LSB:
            rx_size = ( uint16_t )( rx_size + data[i] );
            if( rx_size > MAX_SIZE_COMMAND )
            {
                rx_idx    = 0u;
                frame_bad = 1u; /* answered as CMD_ERROR from the main loop */
                return;
            }
            break;

        case CMD_OFFSET_CMD:
            rx_cmd = data[i];
            break;

        default:
            rx_msg_buffer[rx_idx - CMD_OFFSET_DATA] = data[i];
            break;
        }

        rx_idx++;

        if( ( uint16_t )( rx_idx - CMD_OFFSET_DATA ) == rx_size )
        {
            rx_idx      = 0u;
            frame_ready = 1u;
        }
    }
}

void bridge_proto_poll( void )
{
    if( frame_bad != 0u )
    {
        frame_bad = 0u;
        send_cmd_error( rx_msg_id );
        return;
    }

    if( frame_ready == 0u )
    {
        return;
    }

    frame_ready = 0u;
    cmd_busy    = 1u;
    decode_frame( rx_cmd, rx_msg_id, rx_msg_buffer, rx_size );
    cmd_busy    = 0u;

    /* No LED bookkeeping here on purpose: bus traffic is constant, so what the
     * LED reports is decided in bridge_spi.c where the frame bursts are visible. */
}