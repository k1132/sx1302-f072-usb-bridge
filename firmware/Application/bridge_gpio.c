/*!
 * \file      bridge_gpio.c
 * \brief     GPIO initialisation and REQ_WRITE_GPIO handling.
 *
 * Initial levels:
 *   SX1302_RESET = LOW  (see the polarity note below)
 *   POWER_EN     = LOW  (radio powered off until the host drives it)
 *   all CS       = HIGH (deselected)
 *
 * RESET POLARITY - DIFFERS FROM THE SEMTECH REFERENCE
 *   The Semtech L412 reference board names this pin SX1302_RESET_MCU and
 *   starts it HIGH. On the EBYTE orange CoreCell carrier used here the pin is
 *   plain SX1302_RESET, wired straight through, and it is ACTIVE HIGH:
 *     drive HIGH -> SX1302 held in reset, MISO/SCK go dead (read back 0x00)
 *     drive LOW  -> SX1302 running, 0x5606 reads 0x10 (chip version)
 *   Measured on the bench: with PA2 high every register read returned 0x00;
 *   pulling PA2 low made 0x5606 read 0x10 immediately, reproducibly.
 *
 *   The host agrees: loragw_usb.c lgw_usb_connect() does
 *     mcu_gpio_write(fd, 0, 2, 1);  // set PA2 : SX1302_RESET active
 *     mcu_gpio_write(fd, 0, 2, 0);  // unset PA2 : SX1302_RESET inactive
 *   i.e. it pulses HIGH then leaves the pin LOW. Starting the pin LOW here
 *   therefore both releases the chip at power-up (so chip_id works even
 *   before a reset pulse) and stays consistent with the host's sequence.
 */

#include "bridge_gpio.h"
#include "bridge_config.h"

static void out_init( GPIO_TypeDef *port, uint16_t pin, GPIO_PinState level )
{
    GPIO_InitTypeDef g = { 0 };
    HAL_GPIO_WritePin( port, pin, level );
    g.Pin   = pin;
    g.Mode  = GPIO_MODE_OUTPUT_PP;
    g.Pull  = GPIO_NOPULL;
    g.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init( port, &g );
}

static void in_init( GPIO_TypeDef *port, uint16_t pin )
{
    GPIO_InitTypeDef g = { 0 };
    g.Pin  = pin;
    g.Mode = GPIO_MODE_INPUT;
    g.Pull = GPIO_NOPULL;
    HAL_GPIO_Init( port, &g );
}

void bridge_gpio_init( void )
{
    __HAL_RCC_GPIOA_CLK_ENABLE( );
    __HAL_RCC_GPIOB_CLK_ENABLE( );
    __HAL_RCC_GPIOC_CLK_ENABLE( );

    /* Outputs, with the power-on level applied before the pin becomes an output.
     * SX1302_RESET is ACTIVE HIGH on this carrier: LOW = chip running. */
    out_init( POWER_EN_GPIO_Port,     POWER_EN_Pin,     GPIO_PIN_RESET );
    out_init( SX1302_RESET_GPIO_Port, SX1302_RESET_Pin, GPIO_PIN_RESET );
    out_init( SX1302_CS_GPIO_Port,    SX1302_CS_Pin,    GPIO_PIN_SET   );
    /* SX1261 nRESET is active LOW (host writes 0 then 1); leave it inactive.
     * PA8 is not wired on this build (CN470 has no LBT sub-radio). */
    out_init( SX1261_RESET_GPIO_Port, SX1261_RESET_Pin, GPIO_PIN_SET   );
    out_init( SX1261_CS_GPIO_Port,    SX1261_CS_Pin,    GPIO_PIN_SET   );

    /* Inputs */
    in_init( SX1261_BUSY_GPIO_Port, SX1261_BUSY_Pin );
    in_init( SX1261_DIO1_GPIO_Port, SX1261_DIO1_Pin );
    in_init( PPS_GPIO_Port,         PPS_Pin );
}

bool bridge_gpio_write( uint8_t port, uint8_t pin, uint8_t state )
{
    GPIO_TypeDef *gpio_port;
    GPIO_PinState gpio_state;

    switch( port )
    {
    case 0: gpio_port = GPIOA; break;
    case 1: gpio_port = GPIOB; break;
    case 2: gpio_port = GPIOC; break;
    case 3: gpio_port = GPIOD; break;
    case 4: gpio_port = GPIOE; break;
    case 5: gpio_port = GPIOF; break;
    default: return false;
    }

    if( pin >= 16u )
    {
        return false;
    }

    if( state == 0u )
    {
        gpio_state = GPIO_PIN_RESET;
    }
    else if( state == 1u )
    {
        gpio_state = GPIO_PIN_SET;
    }
    else
    {
        return false;
    }

    HAL_GPIO_WritePin( gpio_port, ( uint16_t )( 1u << pin ), gpio_state );
    return true;
}