/*!
 * \file      bridge_gpio.h
 * \brief     GPIO initialisation and the host-driven REQ_WRITE_GPIO handler.
 */

#ifndef BRIDGE_GPIO_H
#define BRIDGE_GPIO_H

#include <stdbool.h>
#include "stm32f0xx_hal.h"

/* Configure every bridge pin to its power-on state. Call before USB start. */
void bridge_gpio_init( void );

/* Write one pin selected by the host.
 * port: 0=GPIOA 1=GPIOB 2=GPIOC 3=GPIOD 4=GPIOE 5=GPIOF
 * pin : 0..15
 * state: 0=low 1=high
 * returns false when the port/pin/state combination is invalid. */
bool bridge_gpio_write( uint8_t port, uint8_t pin, uint8_t state );

/* Status LED on PC13 (the board LED). */
void bridge_led_init( void );

/* Call from the main loop; drives the blink pattern. */
void bridge_led_poll( void );

/* Radio activity, detected at the SPI layer (see bridge_spi.c):
 *   bridge_led_on_rx() - an uplink frame was read out of the SX1302 RX buffer
 *   bridge_led_on_tx() - a downlink payload was written into the TX buffer
 * Both only record a timestamp; the pattern is chosen at the start of each
 * LED cycle, so a steady stream of events cannot pin the LED on. */
void bridge_led_on_rx( void );
void bridge_led_on_tx( void );

#endif /* BRIDGE_GPIO_H */