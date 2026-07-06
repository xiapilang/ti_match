#include "motor.h"

/* ========== PID 使能标志 ========== */
uint8_t pid_enabled = 0;

/* ========== 编码器脉冲计数 ========== */
uint32_t counter_1_A = 0;
uint32_t counter_2_A = 0;

/* ========== GPIO 编码器中断处理 ========== */
void GROUP1_IRQHandler(void)
{
    switch (DL_GPIO_getPendingInterrupt(GPIOA))
    {
        case DC_MOTOR_AA_IIDX:
            counter_1_A++;
            break;
        default:
            break;
    }

    switch (DL_GPIO_getPendingInterrupt(GPIOB))
    {
        case DC_MOTOR_BA_IIDX:
            counter_2_A++;
            break;
        default:
            break;
    }
}

/* ========== 电机初始化 ========== */
void motor_init(uint8_t motor_id)
{
    DL_GPIO_setPins(DC_MOTOR_STBY_PORT, DC_MOTOR_STBY_PIN);
    if(motor_id == 1){
        DL_Timer_startCounter(PWMA_INST);
        DL_GPIO_setPins(DC_MOTOR_AIN1_PORT, DC_MOTOR_AIN1_PIN);
        DL_GPIO_setPins(DC_MOTOR_AIN2_PORT, DC_MOTOR_AIN2_PIN);
        DL_Timer_setCaptureCompareValue(PWMA_INST, 0, GPIO_PWMA_C0_IDX);
    }
    else if(motor_id == 2){
        DL_Timer_startCounter(PWMA_INST);
        DL_GPIO_setPins(DC_MOTOR_BIN1_PORT, DC_MOTOR_BIN1_PIN);
        DL_GPIO_setPins(DC_MOTOR_BIN2_PORT, DC_MOTOR_BIN2_PIN);
        DL_Timer_setCaptureCompareValue(PWMA_INST, 0, GPIO_PWMA_C1_IDX);
    }
    DL_Timer_startCounter(MOTOR_PID_INST);
    NVIC_EnableIRQ(MOTOR_PID_INST_INT_IRQN);
}

void motor_set_duty(uint8_t motor_id, uint32_t duty)
{
    if(duty > 4000){
        duty = 4000;
    }
    if(motor_id == 1){
        DL_Timer_setCaptureCompareValue(PWMA_INST, duty, GPIO_PWMA_C0_IDX);
    }
    else if(motor_id == 2){
        DL_Timer_setCaptureCompareValue(PWMA_INST, duty, GPIO_PWMA_C1_IDX);
    }
}

// direction: 0 停止，1 正转，2 反转
void motor_set_direction(uint8_t motor_id, uint8_t direction)
{
    if(motor_id == 1){
        if(direction == 0){
            DL_GPIO_setPins(DC_MOTOR_AIN1_PORT, DC_MOTOR_AIN1_PIN);
            DL_GPIO_setPins(DC_MOTOR_AIN2_PORT, DC_MOTOR_AIN2_PIN);
        }
        else if(direction == 1){
            DL_GPIO_setPins(DC_MOTOR_AIN1_PORT, DC_MOTOR_AIN1_PIN);
            DL_GPIO_clearPins(DC_MOTOR_AIN2_PORT, DC_MOTOR_AIN2_PIN);
        }
        else if(direction == 2){
            DL_GPIO_clearPins(DC_MOTOR_AIN1_PORT, DC_MOTOR_AIN1_PIN);
            DL_GPIO_setPins(DC_MOTOR_AIN2_PORT, DC_MOTOR_AIN2_PIN);
        }
    }
    else if(motor_id == 2){
        if(direction == 0){
            DL_GPIO_setPins(DC_MOTOR_BIN1_PORT, DC_MOTOR_BIN1_PIN);
            DL_GPIO_setPins(DC_MOTOR_BIN2_PORT, DC_MOTOR_BIN2_PIN);
        }
        else if(direction == 1){
            DL_GPIO_setPins(DC_MOTOR_BIN1_PORT, DC_MOTOR_BIN1_PIN);
            DL_GPIO_clearPins(DC_MOTOR_BIN2_PORT, DC_MOTOR_BIN2_PIN);
        }
        else if(direction == 2){
            DL_GPIO_clearPins(DC_MOTOR_BIN1_PORT, DC_MOTOR_BIN1_PIN);
            DL_GPIO_setPins(DC_MOTOR_BIN2_PORT, DC_MOTOR_BIN2_PIN);
        }
    }
}

/* ========== 速度计算 & PID 控制 ========== */
float speed_1 = 0;
float speed_2 = 0;

static void calculate_speed(uint8_t motor_id)
{
    if (motor_id == 1) {
        speed_1 = (float)counter_1_A / MOTOR_BIANMAQI * PI * MOTOR_WHEEL_D * 20;
        counter_1_A = 0;
    }
    if (motor_id == 2) {
        speed_2 = (float)counter_2_A / MOTOR_BIANMAQI * PI * MOTOR_WHEEL_D * 20;
        counter_2_A = 0;
    }
}

float kp = 0.5f;
float ki = 0.4f;

uint16_t PWM_1_duty = 0;
uint16_t PWM_2_duty = 0;
float target_speed_1 = 0;
float target_speed_2 = 0;
float last_error_1 = 0;
float last_error_2 = 0;
static float integral_error_1 = 0;
static float integral_error_2 = 0;

static void DC_MOTOR_PID(uint8_t motor_id)
{
    if (motor_id == 1) {
        float error = target_speed_1 - speed_1;
        integral_error_1 += error;
        float output = kp * error + ki * integral_error_1;
        if (output < 0.0f) {
            output = 0.0f;
        }
        if (output > 4000.0f) {
            output = 4000.0f;
        }
        PWM_1_duty = (uint16_t)output;
        last_error_1 = error;
        motor_set_duty(motor_id, PWM_1_duty);
    }
    if (motor_id == 2) {
        float error = target_speed_2 - speed_2;
        integral_error_2 += error;
        float output = kp * error + ki * integral_error_2;
        if (output < 0.0f) {
            output = 0.0f;
        }
        if (output > 4000.0f) {
            output = 4000.0f;
        }
        PWM_2_duty = (uint16_t)output;
        last_error_2 = error;
        motor_set_duty(motor_id, PWM_2_duty);
    }
}

/* ========== PID 定时中断（50ms） ========== */
void MOTOR_PID_INST_IRQHandler(void)
{
    switch (DL_Timer_getPendingInterrupt(MOTOR_PID_INST))
    {
    case DL_TIMER_IIDX_LOAD:
        calculate_speed(1);               /* 所有模式下都精确 50ms 测速 */
        calculate_speed(2);
        if (pid_enabled) {
            DC_MOTOR_PID(1);              /* 仅模式2做PID控制 */
            DC_MOTOR_PID(2);
        }
        break;

    default:
        break;
    }
}