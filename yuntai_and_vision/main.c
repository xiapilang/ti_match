/*
 * 云台视觉跟踪 - Yaw/Pitch 双轴 PID 闭环控制
 * 泰山派 → UART3(dx/dy) → MSPM0 PID(200Hz) → UART1(yaw) / UART2(pitch)
 *
 * 参考: diansai_yuntai_mc02-yuntai_karman / robot_cmd.c
 */
#include "ti_msp_dl_config.h"
#include "clock.h"
#include "interrupt.h"
#include "oled.h"
#include "uart.h"
#include <stdio.h>
#include <stdlib.h>

/* ============================================================
 *  PID 控制频率 (Hz)
 *============================================================
 * SysTick = 1kHz → 每 PID_DIV 个 tick 运行一次 PID
 * PID_DIV=5 → 1000/5 = 200Hz
 */
#define PID_HZ          200
#define PID_DIV         (1000 / PID_HZ)   /* 5 */

/* ============================================================
 *  电机冷却期 (PID 周期数)
 *============================================================
 * 发完脉冲后等待 N 个 PID 周期再允许下次输出，防过调。
 * 值越大越保守、越不容易震荡，但响应越慢。
 */
#define COOLDOWN_CYCLES  10    /* 10 个 PID 周期 = 50ms */

/* ============================================================
 *  Yaw 轴 PID 参数  (参考值, 需根据实际机械标定)
 *============================================================
 * Kp: 比例增益 —— 误差多大就纠多大。太小→响应慢, 太大→震荡
 * Ki: 积分增益 —— 消除稳态残差。太小→有静差, 太大→过冲
 * Kd: 微分增益 —— 抑制超调。太小→震荡, 太大→噪声放大
 * IntegralLimit: 积分饱和上限, 防止积分项无限制累积
 * MaxOut:        PID 输出上限, 防止一次发出过大脉冲
 */
#define YAW_Kp             1.5f
#define YAW_Ki             3.0f
#define YAW_Kd             0.07f
#define YAW_IntegralLimit  100.0f
#define YAW_MaxOut         200.0f

/* ============================================================
 *  Pitch 轴 PID 参数  (参考值, 需根据实际机械标定)
 *============================================================ */
#define PITCH_Kp             1.0f
#define PITCH_Ki             2.0f
#define PITCH_Kd             0.05f
#define PITCH_IntegralLimit  100.0f
#define PITCH_MaxOut         200.0f

/* ============================================================
 *  PID 输出 → 电机脉冲换算
 *============================================================
 * PID 输出单位与 dx_raw 一致 (0.1mm)
 * pulses = |output| × PULSES_PER_DMM / 10
 */
#define PULSES_PER_DMM_YAW    2
#define PULSES_PER_DMM_PITCH  2

/* ============================================================
 *  死区与电机参数
 *============================================================ */
#define DEADBAND_DMM          5    /* |误差| < 0.5mm 不动作 */
#define MOTOR_PULSE_MIN       1    /* 单次最少发 1 个脉冲 */

/* ============================================================
 *  电机基础参数 (来自 yuntai, 不改)
 *============================================================ */
#define MOTOR_CURRENT          127
#define MOTOR_PULSE_STEP        40
#define MOTOR_RESP_TIMEOUT     100
#define MOTOR_STEP_DELAY        10
#define MOTOR_LOST_THRESHOLD    10

/* ============================================================
 *  PID 结构体
 *============================================================ */
typedef struct {
    float Kp, Ki, Kd;
    float IntegralLimit;
    float MaxOut;
    float Integral;
    float PrevError;
    uint8_t First;
} PID_t;

static void PID_Init(PID_t *pid, float kp, float ki, float kd,
                     float iLimit, float maxOut)
{
    pid->Kp = kp;  pid->Ki = ki;  pid->Kd = kd;
    pid->IntegralLimit = iLimit;
    pid->MaxOut = maxOut;
    pid->Integral = 0.0f;
    pid->PrevError = 0.0f;
    pid->First = 1;
}

/* dt = 1/PID_HZ = 0.005s (已计入 Ki/Kd 系数, 此处直接累加) */
static float PID_Update(PID_t *pid, float error)
{
    float pOut, iOut, dOut, output;

    if (pid->First) {
        pid->First = 0;
        pid->PrevError = error;
        pid->Integral = 0.0f;
        return 0.0f;
    }

    /* 比例 */
    pOut = pid->Kp * error;

    /* 积分 (梯形积分, 可抑制突变) */
    pid->Integral += pid->Ki * (error + pid->PrevError) * 0.5f;
    if (pid->Integral >  pid->IntegralLimit) pid->Integral =  pid->IntegralLimit;
    if (pid->Integral < -pid->IntegralLimit) pid->Integral = -pid->IntegralLimit;
    iOut = pid->Integral;

    /* 微分 (基于测量值, 避免微分冲击) */
    dOut = pid->Kd * (error - pid->PrevError);
    pid->PrevError = error;

    /* 合成 + 限幅 */
    output = pOut + iOut + dOut;
    if (output >  pid->MaxOut) output =  pid->MaxOut;
    if (output < -pid->MaxOut) output = -pid->MaxOut;

    return output;
}

/* ============================================================
 *  带 UART3 轮询的延时（不丢视觉数据）
 *============================================================ */
static void delay_poll_ms(uint32_t ms)
{
    uint32_t start = tick_ms;
    while (tick_ms - start < ms) {
        taishanpi_poll();
    }
}

/* ============================================================
 *  电机函数声明
 *============================================================ */
static void motor_startup(UART_Regs *uart);
static void motor_move_rel(UART_Regs *uart, int16_t pulses);

/* ============================================================
 *  OLED 缓冲区
 *============================================================ */
uint8_t oled_buffer[32];

/* ============================================================
 *  main
 *============================================================ */
int main(void)
{
    /* PID 实例 */
    PID_t pid_yaw, pid_pitch;

    SYSCFG_DL_init();
    SysTick_Init();
    OLED_Init();
    Interrupt_Init();

    PID_Init(&pid_yaw,   YAW_Kp,   YAW_Ki,   YAW_Kd,
             YAW_IntegralLimit,   YAW_MaxOut);
    PID_Init(&pid_pitch, PITCH_Kp, PITCH_Ki, PITCH_Kd,
             PITCH_IntegralLimit, PITCH_MaxOut);

    /* 开机画面 */
    OLED_ShowString(0, 0, (uint8_t *)"YunTai PID", 16);
    OLED_ShowString(0, 2, (uint8_t *)"Init motors..", 16);
    delay_poll_ms(1000);

    /* 电机上电 */
    motor_startup(motor_yaw_INST);
    motor_startup(motor_pitch_INST);
    delay_poll_ms(1500);

    /* OLED 静态标签 */
    OLED_Clear();
    OLED_ShowString(0, 0, (uint8_t *)"dx:", 16);
    OLED_ShowString(0, 2, (uint8_t *)"dy:", 16);
    OLED_ShowString(0, 4, (uint8_t *)"rx:", 8);

    /* ========================================================
     *  主循环: PID 以 200Hz 运行, 主循环无限快 (无延时)
     *======================================================== */
    uint32_t last_tick = tick_ms;
    uint32_t cooldown  = 0;

    while (1)
    {
        /* ----- 持续轮询泰山派数据 (不丢帧) ----- */
        taishanpi_poll();

        /* ----- 200Hz PID 节拍 ----- */
        if (tick_ms - last_tick >= PID_DIV) {
            last_tick = tick_ms;

            if (cooldown > 0) {
                cooldown--;
            } else {
                int moved = 0;

                /* Yaw PID */
                if (abs(dx_raw) > DEADBAND_DMM || pid_yaw.Integral != 0.0f) {
                    float yaw_out = PID_Update(&pid_yaw, (float)dx_raw);
                    if (yaw_out > (float)DEADBAND_DMM ||
                        yaw_out < -(float)DEADBAND_DMM) {
                        float abs_out = (yaw_out > 0) ? yaw_out : -yaw_out;
                        int16_t pulses = (int16_t)(abs_out *
                                          PULSES_PER_DMM_YAW / 10);
                        if (pulses < MOTOR_PULSE_MIN) pulses = MOTOR_PULSE_MIN;
                        motor_move_rel(motor_yaw_INST,
                            (yaw_out > 0) ? -pulses : pulses);
                        moved = 1;
                    }
                }

                /* Pitch PID */
                if (abs(dy_raw) > DEADBAND_DMM || pid_pitch.Integral != 0.0f) {
                    float pit_out = PID_Update(&pid_pitch, (float)dy_raw);
                    if (pit_out > (float)DEADBAND_DMM ||
                        pit_out < -(float)DEADBAND_DMM) {
                        float abs_out = (pit_out > 0) ? pit_out : -pit_out;
                        int16_t pulses = (int16_t)(abs_out *
                                          PULSES_PER_DMM_PITCH / 10);
                        if (pulses < MOTOR_PULSE_MIN) pulses = MOTOR_PULSE_MIN;
                        motor_move_rel(motor_pitch_INST,
                            (pit_out > 0) ? pulses : -pulses);
                        moved = 1;
                    }
                }

                if (moved) {
                    cooldown = COOLDOWN_CYCLES;
                }
            }
        }

        /* ----- OLED 更新 (~50ms) ----- */
        if (taishanpi_INST->STAT & 0x00000004u) {
            static uint32_t oled_tick = 0;
            if (oled_tick % 5000 == 0) {
                /* dx */
                int16_t v = dx_raw;
                char sign = (v >= 0) ? '+' : '-';
                if (v < 0) v = -v;
                sprintf((char *)oled_buffer, "%c%d.%dmm",
                        sign, v / 10, v % 10);
                OLED_ShowString(24, 0, oled_buffer, 16);

                /* dy */
                v = dy_raw;
                sign = (v >= 0) ? '+' : '-';
                if (v < 0) v = -v;
                sprintf((char *)oled_buffer, "%c%d.%dmm",
                        sign, v / 10, v % 10);
                OLED_ShowString(24, 2, oled_buffer, 16);

                /* rx 计数 */
                sprintf((char *)oled_buffer, "%d", rx_cnt);
                OLED_ShowString(24, 4, oled_buffer, 8);
            }
            oled_tick++;
        }
    }
}

/* ============================================================
 *  电机启动
 *============================================================ */
static void motor_startup(UART_Regs *uart)
{
    uint8_t data = MOTOR_CURRENT;
    motor_send_cmd(uart, 0x14, &data, 1);
    delay_poll_ms(300);
}

/* ============================================================
 *  相对旋转 (分步 + 丢步保护)
 *============================================================ */
static void motor_move_rel(UART_Regs *uart, int16_t pulses)
{
    uint8_t  dir;
    uint16_t abs_pulse, remaining, step;

    if (pulses >= 0) {
        dir = 0x01;
        abs_pulse = (uint16_t)pulses;
    } else {
        dir = 0x00;
        abs_pulse = (uint16_t)(-pulses);
    }

    remaining = abs_pulse;

    while (remaining > 0) {
        step = (remaining > MOTOR_PULSE_STEP) ? MOTOR_PULSE_STEP : remaining;

        uint8_t data[5] = {
            dir, 0x00, 0x00,
            step & 0xFF, (step >> 8) & 0xFF
        };

        motor_send_cmd(uart, 0x11, data, 5);

        if (motor_read_line(uart, MOTOR_RESP_TIMEOUT) == 0) {
            int32_t offset;
            if (motor_parse_offset(&offset) == 0) {
                if (offset < (int32_t)step - MOTOR_LOST_THRESHOLD) {
                    delay_poll_ms(500);
                }
            }
        }
        remaining -= step;
        delay_poll_ms(MOTOR_STEP_DELAY);
    }
}
