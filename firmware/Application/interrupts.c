/*!
 * \file      interrupts.c
 * \brief     Core and USB interrupt handlers for the bridge.
 *
 * The CANable reference firmware also had a CEC_CAN_IRQHandler here; it is
 * removed because this project has no CAN peripheral in use.
 */

#include "stm32f0xx_hal.h"

/* Provided by usbd_conf.c */
extern PCD_HandleTypeDef hpcd_USB_FS;

void NMI_Handler( void )
{
    while( 1 )
    {
    }
}

void HardFault_Handler( void )
{
    while( 1 )
    {
    }
}

/* USB device interrupts, dispatches to the USB device library */
void USB_IRQHandler( void )
{
    HAL_PCD_IRQHandler( &hpcd_USB_FS );
}

/* 1 ms time base used by HAL_GetTick() and HAL_Delay() */
void SysTick_Handler( void )
{
    HAL_IncTick( );
    HAL_SYSTICK_IRQHandler( );
}