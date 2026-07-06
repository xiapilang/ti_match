/*
 * 最小测试：只看 UART3 能不能收到数据
 * 编译时把 main.c 排除，把这个加进去
 */
#include "ti_msp_dl_config.h"
#include "clock.h"
#include "interrupt.h"
#include "oled.h"

volatile uint16_t rx_cnt = 0;

int main(void)
{
    SYSCFG_DL_init();
    SysTick_Init();
    OLED_Init();
    Interrupt_Init();

    OLED_ShowString(0, 0, (uint8_t *)"UART3 TEST", 16);
    OLED_ShowString(0, 2, (uint8_t *)"rx:", 16);

    while (1)
    {
        /* 轮询 UART3 */
        int loops = 0;
        while (loops < 20) {
            if (taishanpi_INST->STAT & 0x00000004u) break;
            (void)(uint8_t)(taishanpi_INST->RXDATA);
            rx_cnt++;
            loops++;
        }

        /* OLED 每 ~200ms 刷新 */
        {
            static uint32_t t = 0;
            if (t % 200000 == 0) {
                char s[20];
                uint8_t oled_buf[32];
                sprintf((char *)oled_buf, "rx:%d", rx_cnt);
                OLED_ShowString(24, 2, oled_buf, 16);
                /* 也显示 STAT 寄存器值 */
                sprintf((char *)oled_buf, "S:%08lX", taishanpi_INST->STAT);
                OLED_ShowString(0, 4, oled_buf, 8);
            }
            t++;
        }
    }
}
