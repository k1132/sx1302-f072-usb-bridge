/*!
 * \file      usbd_cdc_if.h
 * \brief     CDC interface for the SX1302 bridge.
 */

#ifndef __USBD_CDC_IF_H__
#define __USBD_CDC_IF_H__

#include "usbd_cdc.h"

/* CDC Interface callback set */
extern USBD_CDC_ItfTypeDef USBD_Interface_fops_FS;

/* Send a frame. The buffer is used in place (no copy), so it must stay valid
 * and untouched until bridge_usb_tx_busy() returns 0. */
uint8_t CDC_Transmit_FS( uint8_t *Buf, uint16_t Len );

/* 1 while a transmission is still in progress */
uint8_t bridge_usb_tx_busy( void );

#endif /* __USBD_CDC_IF_H__ */