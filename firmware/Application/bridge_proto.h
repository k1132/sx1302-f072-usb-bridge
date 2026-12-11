/*!
 * \file      bridge_proto.h
 * \brief     USB CDC framing and command dispatch for the SX1302 bridge.
 */

#ifndef BRIDGE_PROTO_H
#define BRIDGE_PROTO_H

#include <stdint.h>

/* Command / order identifiers (identical to com_usb_msg_def.h) */
#define ORDER_ID_REQ_PING             0x00u
#define ORDER_ID_REQ_GET_STATUS       0x01u
#define ORDER_ID_REQ_BOOTLOADER_MODE  0x02u
#define ORDER_ID_REQ_RESET            0x03u
#define ORDER_ID_REQ_WRITE_GPIO       0x04u
#define ORDER_ID_REQ_MULTIPLE_SPI     0x05u

#define ORDER_ID_ACK_PING             0x40u
#define ORDER_ID_ACK_GET_STATUS       0x41u
#define ORDER_ID_ACK_BOOTLOADER_MODE  0x42u
#define ORDER_ID_ACK_RESET            0x43u
#define ORDER_ID_ACK_WRITE_GPIO       0x44u
#define ORDER_ID_ACK_MULTIPLE_SPI     0x45u
#define ORDER_ID_CMD_ERROR            0xFFu

/* Frame header offsets */
#define CMD_OFFSET_ID       0u
#define CMD_OFFSET_SIZE_MSB 1u
#define CMD_OFFSET_SIZE_LSB 2u
#define CMD_OFFSET_CMD      3u
#define CMD_OFFSET_DATA     4u

/* Payload lengths of the fixed-size ACKs */
#define ACK_PING_SIZE         21u  /* 12 bytes UID + 9 bytes version */
#define ACK_GET_STATUS_SIZE    6u  /* 4 bytes tick + 2 bytes temperature */
#define ACK_WRITE_GPIO_SIZE    1u
#define ACK_RESET_SIZE         1u
#define ACK_BOOTLOADER_SIZE    0u
#define CMD_ERROR_SIZE         0u

void bridge_proto_init( void );

/* Feed raw CDC OUT data. Called from USB interrupt context; it only buffers
 * bytes and flags a complete frame, it never touches the SPI bus. */
void bridge_proto_rx( const uint8_t *data, uint16_t len );

/* Execute a pending command and answer it. Called from the main loop. */
void bridge_proto_poll( void );

#endif /* BRIDGE_PROTO_H */