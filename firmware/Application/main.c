/*!
 * \file      main.c
 * \brief     SX1302 USB-SPI bridge on STM32F072, bare metal.
 *
 * Flow:
 *   system_init()   HAL + HSI48 + CRS (USB needs 48 MHz without a crystal)
 *   gpio_init()     power enable, resets, chip selects, inputs
 *   spi_init()      SPI1 master, mode 0, 6 MHz, software NSS
 *   proto_init()    frame parser state
 *   usb_init()      USBD + CDC-ACM, enumerates as /dev/ttyACM0
 *   loop            bridge_proto_poll(): execute one command, send the ACK
 */

#include "stm32f0xx_hal.h"

#include "system.h"
#include "usb_device.h"

#include "bridge_config.h"
#include "bridge_gpio.h"
#include "bridge_spi.h"
#include "bridge_proto.h"

void Error_Handler( void )
{
    __disable_irq( );
    while( 1 )
    {
    }
}

int main( void )
{
    /* HAL_Init, 48 MHz from HSI48, CRS locked on USB SOF, SysTick 1 ms */
    system_init( );

    /* Pins come up before USB so the radio is in a known state */
    bridge_gpio_init( );
    bridge_led_init( );
    bridge_spi_init( );
    bridge_proto_init( );

    usb_init( );

    while( 1 )
    {
        bridge_proto_poll( );
        bridge_led_poll( );
    }
}