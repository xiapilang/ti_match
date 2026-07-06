#include "ti_msp_dl_config.h"
#include "interrupt.h"
#include "clock.h"

void Interrupt_Init(void)
{
    /* 仅 SysTick 中断用于时钟，无其他中断 */
}

void SysTick_Handler(void)
{
    tick_ms++;
}
