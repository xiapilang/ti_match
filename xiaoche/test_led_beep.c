/*
 * LED / BEEP 测试文件
 * LED: PB.8   BEEP: PA.27
 *
 * 现象：
 *   LED  亮 500ms → 灭 500ms → 循环
 *   BEEP 响 200ms → 停 800ms → 循环
 */

#include "ti_msp_dl_config.h"

static void delay_ms(uint32_t ms)
{
    while (ms--) delay_cycles(80000);
}

int main(void)
{
    SYSCFG_DL_init();

    while (1)
    {
        /* LED 亮 + BEEP 响 */
        DL_GPIO_setPins(LED_PORT, LED_PIN_LED_PIN);
        DL_GPIO_setPins(BEEP_PORT, BEEP_PIN_BEEP_PIN);
        delay_ms(200);

        /* BEEP 停，LED 继续亮 */
        DL_GPIO_clearPins(BEEP_PORT, BEEP_PIN_BEEP_PIN);
        delay_ms(300);

        /* LED 灭 */
        DL_GPIO_clearPins(LED_PORT, LED_PIN_LED_PIN);
        delay_ms(500);
    }
}
