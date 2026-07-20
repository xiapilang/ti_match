/*
 * Copyright (c) 2021, Texas Instruments Incorporated
 * All rights reserved.
 */

#include "ti_msp_dl_config.h"
#include "stdio.h"
#include "oled_hardware_i2c.h"
#include "motor.h"
#include "jy61p.h"
#include "gray.h"
#include "tracking.h"

static uint8_t oled_buffer[32];
static uint8_t phase   = 1;
static uint8_t key1_ok = 0;
static void delay_ms(uint32_t ms)
{
    while (ms--) delay_cycles(DELAY_CYCLES_PER_MS);
}

/* PIT ISR：10ms 基准；灰度/状态 10ms，测速/PI 和 Yaw_g 50ms。 */
void TIMG6_IRQHandler(void)
{
    static uint8_t divider_50ms = 0;
    static float yaw_last;
    static uint8_t yaw_init = 0;
    uint8_t run_50ms = 0;

    switch (DL_TimerG_getPendingInterrupt(PIT_INST))
    {
        case DL_TIMER_IIDX_LOAD:
            /* 多个10ms周期合成一次严格的50ms速度控制周期。 */
            divider_50ms++;
            if (divider_50ms >= SPEED_CONTROL_DIVIDER)
            {
                divider_50ms = 0;
                run_50ms = 1;

                if (!yaw_init)
                {
                    yaw_last = Yaw;
                    yaw_init = 1;
                }
                else
                {
                    float diff = Yaw - yaw_last;
                    float yaw_rate_raw = diff / SPEED_CONTROL_PERIOD_S;
                    yaw_last = Yaw;
                    Yaw_g = YAW_RATE_FILTER_ALPHA * Yaw_g +
                        (1.0f - YAW_RATE_FILTER_ALPHA) * yaw_rate_raw;
                }
            }

            /* 角度外环优先使用本周期刚更新的 Yaw_g。 */
            tracking_update_10ms();

            if (run_50ms)
                tracking_speed_control_50ms();
            break;

        default:
            break;
    }
}

int main(void)
{
    SYSCFG_DL_init();

    OLED_Init();

    NVIC_EnableIRQ(GPIOA_INT_IRQn);
    NVIC_EnableIRQ(GPIOB_INT_IRQn);

    jy61p_Init();

    motor_init(1);
    motor_init(2);

    DL_TimerG_startCounter(PIT_INST);
    NVIC_EnableIRQ(PIT_INST_INT_IRQN);

    delay_ms(STARTUP_DELAY_MS);

    while (1)
    {
        /* ---- KEY1 循环: 1→2→3→4→5→1 ---- */
        if (DL_GPIO_readPins(KEY_PORT, KEY_KEY1_PIN) == 0)
        {
            delay_ms(KEY_DEBOUNCE_MS);
            if (DL_GPIO_readPins(KEY_PORT, KEY_KEY1_PIN) == 0)
            {
                if (!key1_ok)
                {
                    key1_ok = 1;

                    /* 相位推进 1→4→5→1 */
                    if (phase == 1)       phase = 4;
                    else if (phase == 4)  phase = 5;
                    else                  phase = 1;

                    if (phase == 1 || phase == 5)
                    {
                        motor_enable = 0;
                        motor_set_duty(1, 0);
                        motor_set_duty(2, 0);
                    }
                    else /* phase == 4 */
                    {
                        motor_set_direction(1, 1);
                        motor_set_direction(2, 1);
                        tracking_reset_pid();
                        motor_enable = 1;
                    }

                    OLED_Clear();
                }
            }
        }
        else
        {
            key1_ok = 0;
        }

        /* ---- OLED ---- */
        sprintf((char *)oled_buffer, "Phase:%d         ", phase);
        OLED_ShowString(0, 0, oled_buffer, 16);

        if (phase == 1)
        {
            OLED_ShowString(0, 2, (uint8_t *)"Wait Gyro...", 16);
            OLED_ShowString(0, 4, (uint8_t *)"KEY1 -> Start", 16);
            OLED_ShowString(0, 6, (uint8_t *)"                ", 16);
        }
        else if (phase == 4)
        {
            sprintf((char *)oled_buffer, "L:%5.2f R:%5.2f",
                speed_2 / OLED_SPEED_UNIT_MM_S,
                speed_1 / OLED_SPEED_UNIT_MM_S);
            OLED_ShowString(0, 2, oled_buffer, 16);

            sprintf((char *)oled_buffer, "Yaw:%7.1f    ", Yaw);
            OLED_ShowString(0, 4, oled_buffer, 16);

            sprintf((char *)oled_buffer, "Yg :%7.1f    ", Yaw_g);
            OLED_ShowString(0, 6, oled_buffer, 16);
        }
        else
        {
            OLED_ShowString(0, 2, (uint8_t *)"STOP", 16);
            OLED_ShowString(0, 4, (uint8_t *)"KEY1 -> Restart", 16);
            OLED_ShowString(0, 6, (uint8_t *)"                ", 16);
        }

        /* 这里只限制按键/OLED刷新，控制周期由 PIT 独立保证。 */
        delay_ms(OLED_REFRESH_DELAY_MS);
    }
}
