/*
 * Copyright (c) 2021, Texas Instruments Incorporated
 * All rights reserved.
 */

#include "ti_msp_dl_config.h"
#include "stdio.h"
#include "jy61p.h"
#include "oled_hardware_i2c.h"
#include "motor.h"

/* ========== 循迹参数 ========== */
#define FOLLOWLINE_BASE_M1   1000   /* 右轮基准 PWM，补偿阻力 */
#define FOLLOWLINE_BASE_M2   1000   /* 左轮基准 PWM */
#define FOLLOWLINE_BIAS_MAX  600    /* 差速上限 */
/* ============================ */

extern float speed_1, speed_2;
extern float target_speed_1, target_speed_2;

static uint8_t oled_buffer[32];
static uint8_t mode = 1;
static uint8_t key1_pressed = 0;

static const int followline_weight[8] = {240, 120, 100, 60, -60, -100, -120, -240};

static void delay_ms(uint32_t ms)
{
    while (ms--) delay_cycles(80000);
}

/* ========== 灰度传感器读取 ========== */
static void GraySensor_ReadAllChannels(uint8_t results[8])
{
    for (uint8_t ch = 0; ch < 8; ch++)
    {
        if (ch & 0x01) DL_GPIO_setPins(GREY_PORT, GREY_AD0_PIN);
        else           DL_GPIO_clearPins(GREY_PORT, GREY_AD0_PIN);
        if (ch & 0x02) DL_GPIO_setPins(GREY_PORT, GREY_AD1_PIN);
        else           DL_GPIO_clearPins(GREY_PORT, GREY_AD1_PIN);
        if (ch & 0x04) DL_GPIO_setPins(GREY_PORT, GREY_AD2_PIN);
        else           DL_GPIO_clearPins(GREY_PORT, GREY_AD2_PIN);

        delay_cycles(3200);

        results[ch] = DL_GPIO_readPins(GREY_PORT, GREY_OUT_PIN) ? 1 : 0;
    }
}

/* ========== 循线：无黑线→PID直走，有黑线→差速转向 ========== */
static void followline(void)
{
    uint8_t sv[8];
    int bias = 0, blackdetected = 0, i;

    GraySensor_ReadAllChannels(sv);

    for (i = 0; i < 8; i++)
    {
        bias += sv[i] * followline_weight[i];
        if (sv[i] == 1) blackdetected++;
    }

    if (blackdetected == 0)
    {
        /* 无黑线：PID 闭环直走 */
        pid_enabled = 1;
    }
    else
    {
        /* 有黑线：关闭 PID，差速循线 */
        pid_enabled = 0;
        bias = bias / blackdetected;
        bias = bias * 4;

        if (bias >  FOLLOWLINE_BIAS_MAX) bias =  FOLLOWLINE_BIAS_MAX;
        if (bias < -FOLLOWLINE_BIAS_MAX) bias = -FOLLOWLINE_BIAS_MAX;

        motor_set_duty(1, FOLLOWLINE_BASE_M1 + bias);
        motor_set_duty(2, FOLLOWLINE_BASE_M2 - bias);
    }
}

int main(void)
{
    SYSCFG_DL_init();

    jy61p_Init();
    OLED_Init();

    NVIC_EnableIRQ(GPIOA_INT_IRQn);
    NVIC_EnableIRQ(GPIOB_INT_IRQn);

    motor_init(1);
    motor_init(2);

    delay_ms(2000);

    while (1)
    {
        /* ---- KEY1：循环切换 1→2→3→1 ---- */
        if (DL_GPIO_readPins(KEY_PORT, KEY_KEY1_PIN) == 0)
        {
            delay_ms(20);
            if (DL_GPIO_readPins(KEY_PORT, KEY_KEY1_PIN) == 0)
            {
                if (!key1_pressed)
                {
                    key1_pressed = 1;

                    if (mode == 1)
                    {
                        mode = 2;
                        motor_set_direction(1, 1);
                        motor_set_direction(2, 1);
                        target_speed_1 = 300;
                        target_speed_2 = 300;
                        pid_enabled = 1;
                    }
                    else if (mode == 2)
                    {
                        mode = 3;
                        pid_enabled = 1;              /* 初始无黑线，PID 直走 */
                        target_speed_1 = 300;
                        target_speed_2 = 300;
                        motor_set_direction(1, 1);
                        motor_set_direction(2, 1);
                    }
                    else
                    {
                        mode = 1;
                        pid_enabled = 0;
                        motor_set_duty(1, 0);
                        motor_set_duty(2, 0);
                    }

                    OLED_Clear();
                }
            }
        }
        else
        {
            key1_pressed = 0;
        }

        /* ---- 显示 ---- */
        if (mode == 1)
        {
            OLED_ShowString(0, 0, (uint8_t *)"Roll:", 16);
            OLED_ShowString(0, 2, (uint8_t *)"Pitch:", 16);
            OLED_ShowString(0, 4, (uint8_t *)"Yaw:", 16);

            sprintf((char *)oled_buffer, "%-6.1f", Roll);
            OLED_ShowString(48, 0, oled_buffer, 16);
            sprintf((char *)oled_buffer, "%-6.1f", Pitch);
            OLED_ShowString(48, 2, oled_buffer, 16);
            sprintf((char *)oled_buffer, "%-6.1f", Yaw);
            OLED_ShowString(48, 4, oled_buffer, 16);
        }
        else if (mode == 2)
        {
            float m1_cur = speed_1 / 1000.0f;
            float m2_cur = speed_2 / 1000.0f;

            OLED_ShowString(0, 0, (uint8_t *)"M1:", 16);
            OLED_ShowString(0, 2, (uint8_t *)"M2:", 16);
            OLED_ShowString(0, 4, (uint8_t *)"Yaw:", 16);

            sprintf((char *)oled_buffer, "%-5.2f m/s", m1_cur);
            OLED_ShowString(32, 0, oled_buffer, 16);
            sprintf((char *)oled_buffer, "%-5.2f m/s", m2_cur);
            OLED_ShowString(32, 2, oled_buffer, 16);
            sprintf((char *)oled_buffer, "%-6.1f", Yaw);
            OLED_ShowString(48, 4, oled_buffer, 16);
        }
        else
        {
            followline();

            OLED_ShowString(0, 0, (uint8_t *)"L Spd:", 16);
            OLED_ShowString(0, 2, (uint8_t *)"R Spd:", 16);
            OLED_ShowString(0, 4, (uint8_t *)"Base:", 16);

            sprintf((char *)oled_buffer, "%-5.2f m/s", speed_1 / 1000.0f);
            OLED_ShowString(48, 0, oled_buffer, 16);
            sprintf((char *)oled_buffer, "%-5.2f m/s", speed_2 / 1000.0f);
            OLED_ShowString(48, 2, oled_buffer, 16);
            sprintf((char *)oled_buffer, "M1:%d M2:%d", FOLLOWLINE_BASE_M1, FOLLOWLINE_BASE_M2);
            OLED_ShowString(48, 4, oled_buffer, 16);
        }

        delay_ms(15);
    }
}