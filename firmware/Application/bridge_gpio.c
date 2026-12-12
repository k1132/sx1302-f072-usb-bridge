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
#include "usb_device.h"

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

/* -------------------------------------------------------------------------- */
/* Status LED on PC13                                                          */
/*                                                                            */
/* Diagnostics only, no console and no scope needed:                           */
/*                                                                            */
/*   USB not configured : 100/100 ms            -> 5 Hz blink (fault)          */
/*   configured, silent : 60/940 ms             -> one tick per second         */
/*   uplink received    : 60/140/60/740 ms      -> two ticks                   */
/*   downlink sent      : 60/140/60/140/60/640  -> three ticks                 */
/*                                                                            */
/* Note there is deliberately NO "SPI traffic" state: libloragw over USB polls  */
/* the bridge almost continuously, so bus traffic is always present and says    */
/* nothing. What matters on the air side is the two burst windows the host      */
/* touches only when a frame moves (see bridge_spi.c). Holding the LED on for   */
/* every command just leaves it permanently lit - measured, GPIOC ODR stayed 0. */
/* -------------------------------------------------------------------------- */

#define LED_Pin                   GPIO_PIN_13
#define LED_Port                  GPIOC

/* Most F072C8T6 boards wire the LED between 3V3 and PC13, so pulling the pin
 * LOW lights it. Measured on this board: ODR bit13 = 0 while lit. */
#define BRIDGE_LED_ACTIVE_LOW     1

#if BRIDGE_LED_ACTIVE_LOW
#define LED_ON                    GPIO_PIN_RESET
#define LED_OFF                   GPIO_PIN_SET
#else
#define LED_ON                    GPIO_PIN_SET
#define LED_OFF                   GPIO_PIN_RESET
#endif

/* An event within this window colours the next cycle. Long enough to be seen,
 * short enough that a single uplink does not keep the LED busy for a minute. */
#define LED_EVENT_WINDOW_MS       3000u

static const uint16_t led_pat_uncfg[2] = { 100u, 100u };
static const uint16_t led_pat_idle[2]  = { 60u, 940u };
static const uint16_t led_pat_rx[4]    = { 60u, 140u, 60u, 740u };
static const uint16_t led_pat_tx[6]    = { 60u, 140u, 60u, 140u, 60u, 640u };

static uint8_t         led_step;
static uint8_t         led_started;
static uint32_t        led_next_tick;
static uint32_t        led_last_rx_tick;
static uint32_t        led_last_tx_tick;
static const uint16_t *led_pat;
static uint8_t         led_pat_len;

static uint8_t led_usb_configured( void )
{
    return ( hUsbDeviceFS.dev_state == USBD_STATE_CONFIGURED ) ? 1u : 0u;
}

void bridge_led_init( void )
{
    uint32_t now = HAL_GetTick( );

    out_init( LED_Port, LED_Pin, LED_OFF );

    led_step      = 0u;
    led_started   = 1u;
    led_next_tick = now;
    led_pat       = led_pat_idle;
    led_pat_len   = 2u;

    /* Age the timestamps artificially so boot does not look like activity. */
    led_last_rx_tick = now - LED_EVENT_WINDOW_MS - 1u;
    led_last_tx_tick = now - LED_EVENT_WINDOW_MS - 1u;
}

void bridge_led_on_rx( void )
{
    led_last_rx_tick = HAL_GetTick( );
}

void bridge_led_on_tx( void )
{
    led_last_tx_tick = HAL_GetTick( );
}

void bridge_led_poll( void )
{
    uint32_t now;
    uint32_t rx_age;
    uint32_t tx_age;

    if( led_started == 0u )
    {
        return;
    }

    now = HAL_GetTick( );

    /* New cycle: pick the pattern to play. */
    if( led_step == 0u )
    {
        if( led_usb_configured( ) == 0u )
        {
            led_pat     = led_pat_uncfg;
            led_pat_len = 2u;
        }
        else
        {
            rx_age = now - led_last_rx_tick;
            tx_age = now - led_last_tx_tick;

            if( ( tx_age < LED_EVENT_WINDOW_MS ) && ( tx_age <= rx_age ) )
            {
                led_pat     = led_pat_tx;
                led_pat_len = 6u;
            }
            else if( rx_age < LED_EVENT_WINDOW_MS )
            {
                led_pat     = led_pat_rx;
                led_pat_len = 4u;
            }
            else
            {
                led_pat     = led_pat_idle;
                led_pat_len = 2u;
            }
        }
    }

    if( ( int32_t )( now - led_next_tick ) < 0 )
    {
        return;
    }

    /* Even steps are ON, odd steps are OFF. */
    if( ( led_step & 1u ) == 0u )
    {
        HAL_GPIO_WritePin( LED_Port, LED_Pin, LED_ON );
    }
    else
    {
        HAL_GPIO_WritePin( LED_Port, LED_Pin, LED_OFF );
    }

    led_next_tick = now + led_pat[led_step];

    led_step++;
    if( led_step >= led_pat_len )
    {
        led_step = 0u;
    }
}
