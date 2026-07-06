/*
 * 最小测试 V2：完全跳过 OLED 和电机，只看 UART3
 */
#include "ti_msp_dl_config.h"
#include "clock.h"
#include <stdio.h>

volatile uint16_t rx_cnt = 0;
static uint8_t rx_buf[5];
static uint8_t rx_idx = 0;
volatile int16_t dx_raw = 0;
volatile int16_t dy_raw = 0;

int main(void)
{
    SYSCFG_DL_init();
    SysTick_Init();

    while (1)
    {
        /* 轮询 UART3 */
        int loops = 0;
        while (loops < 20) {
            if (taishanpi_INST->STAT & 0x00000004u) break;
            uint8_t byte = (uint8_t)(taishanpi_INST->RXDATA);
            rx_cnt++;

            if (byte == 0xA5 && rx_idx == 0) {
                rx_buf[0] = byte; rx_idx = 1;
            } else if (rx_idx > 0 && rx_idx < 5) {
                rx_buf[rx_idx] = byte; rx_idx++;
            }
            if (rx_idx >= 5 && rx_buf[0] == 0xA5) {
                dx_raw = (int16_t)(rx_buf[1] | (rx_buf[2] << 8));
                dy_raw = (int16_t)(rx_buf[3] | (rx_buf[4] << 8));
                rx_idx = 0;
            }
            loops++;
        }
    }
}
