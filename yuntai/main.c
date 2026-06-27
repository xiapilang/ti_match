/*
 * Copyright (c) 2021, Texas Instruments Incorporated
 * All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 *
 * *  Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 *
 * *  Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 *
 * *  Neither the name of Texas Instruments Incorporated nor the names of
 *    its contributors may be used to endorse or promote products derived
 *    from this software without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
 * AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO,
 * THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT OWNER OR
 * CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
 * EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
 * PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS;
 * OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY,
 * WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR
 * OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE,
 * EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "ti_msp_dl_config.h"
#include "delay.h"
#include "oled.h"
#include <stdio.h>
#include "uart.h"

/* ========== 可调参数 ========== */

/** 运行电流 (1~255)，默认 127=半电流，200≈80% */
#define MOTOR_CURRENT         127

/** 每次发送的脉冲数，越小越不容易丢步 */
#define MOTOR_PULSE_STEP      40

/** 发完指令后等待返回值的时间上限 (ms) */
#define MOTOR_RESP_TIMEOUT    100

/** 每两步之间的延时 (ms)，越大转速越慢 */
#define MOTOR_STEP_DELAY      10

/** 丢步阈值：实际脉冲比目标少超过此值则触发保护 */
#define MOTOR_LOST_THRESHOLD  10

/* ========== 函数声明 ========== */
static int motor_startup(void);

int main(void)
{
    uint32_t loop_cnt = 0;
    uint8_t  dir      = 0x01;  /* 0x01=正转, 0x00=反转 */

    SYSCFG_DL_init();
    OLED_Init();
    OLED_ColorTurn(0);
    OLED_DisplayTurn(0);
    OLED_Clear();

    /* 只开 UART0 调试口中断，UART2 用轮询 */
    NVIC_EnableIRQ(PRINT_INST_INT_IRQN);

    /* === 等待电机自身启动完成 === */
    OLED_ShowString(0, 0, (u8 *)"WAIT...", 16);
    OLED_Refresh();
    delay_ms(2000);  /* 等电机 Flash 加载 + Boot 信息发送完毕 */

    /* 排空电机启动时发来的 Boot 信息 */
    {
        uint8_t dummy;
        while (!DL_UART_isRXFIFOEmpty(DCC101v1_2_INST)) {
            dummy = (uint8_t)DL_UART_receiveData(DCC101v1_2_INST);
            (void)dummy;
        }
    }

    /* === 启动：设电流 === */
    if (motor_startup() != 0) {
        OLED_ShowString(0, 0, (u8 *)"ERR: CURR", 16);
        OLED_Refresh();
        while (1) {
            DL_GPIO_togglePins(LED_PORT, LED_LED0_PIN | LED_LED1_PIN);
            delay_ms(200);
        }
    }

    OLED_ShowString(0, 0, (u8 *)"MOTOR OK", 16);
    OLED_Refresh();

    /* === 主循环 === */
    while (1) {
        /* ③ 构造并发送小步进指令 */
        {
            uint8_t data[5];
            uint16_t pulse = MOTOR_PULSE_STEP;

            data[0] = dir;
            data[1] = 0x00;
            data[2] = 0x00;
            data[3] = pulse & 0xFF;
            data[4] = (pulse >> 8) & 0xFF;

            motor_send_cmd(0x11, data, 5);
        }

        /* ④ 轮询读取返回值 */
        if (motor_read_line(MOTOR_RESP_TIMEOUT) == 0) {
            int32_t offset;
            if (motor_parse_offset(&offset) == 0) {
                if (offset < MOTOR_PULSE_STEP - MOTOR_LOST_THRESHOLD) {
                    /* 丢步 → 暂停一下等电机恢复 */
                    delay_ms(500);
                }
            }
        }

        /* 步间延时 */
        delay_ms(MOTOR_STEP_DELAY);

        /* LED 闪烁 ~2s 周期 + 串口心跳 */
        loop_cnt++;
        if (loop_cnt >= 12) {
            loop_cnt = 0;
            DL_GPIO_togglePins(LED_PORT, LED_LED0_PIN | LED_LED1_PIN);
            UART_send_string(PRINT_INST, "running...\n");
        }
    }
}

/* ========== 电机启动序列 ========== */
static int motor_startup(void)
{
    uint8_t data;

    data = MOTOR_CURRENT;
    motor_send_cmd(0x14, &data, 1);
    delay_ms(500);   /* 等 Flash 写入完成，不读返回值 */
    return 0;
}
