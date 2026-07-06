#include "ti_msp_dl_config.h"
#include "jy61p.h"

static uint8_t RxBuffer[11];
static volatile uint8_t RxState = 0;
static uint8_t RxIndex = 0;
float Roll, Pitch, Yaw;

/* 软件归零偏移量 */
static float roll_offset  = 0.0f;
static float pitch_offset = 0.0f;
static float yaw_offset   = 0.0f;
static uint8_t offset_ready = 0;

/* 角度解包裹状态 */
static float prev_roll  = 0.0f;
static float prev_pitch = 0.0f;
static float prev_yaw   = 0.0f;
static float wrap_roll  = 0.0f;
static float wrap_pitch = 0.0f;
static float wrap_yaw   = 0.0f;
static uint8_t first_reading = 1;

/**
 * @brief       角度解包裹：检测 ±180° 跳变并累积 360° 补偿
 */
static float jy61p_Unwrap(float raw, float *prev, float *wrap)
{
    float diff;

    if (first_reading)
    {
        *prev = raw;
        *wrap = 0.0f;
        return raw;
    }

    diff = raw - *prev;

    if (diff > 180.0f)
    {
        *wrap -= 360.0f;
    }
    else if (diff < -180.0f)
    {
        *wrap += 360.0f;
    }

    *prev = raw;
    return raw + *wrap;
}

/* UART0 中断使能 */
void jy61p_Init(void)
{
    NVIC_ClearPendingIRQ(JY61P_INST_INT_IRQN);
    NVIC_EnableIRQ(JY61P_INST_INT_IRQN);
}

/* 重新归零 */
void jy61p_ResetZero(void)
{
    offset_ready  = 0;
    first_reading = 1;
    wrap_roll  = 0.0f;
    wrap_pitch = 0.0f;
    wrap_yaw   = 0.0f;
}

/* UART0 中断处理 */
void JY61P_INST_IRQHandler(void)
{
    uint8_t RxData = DL_UART_Main_receiveData(JY61P_INST);
    jy61p_ReceiveData(RxData);
}

/**
 * @brief       数据包处理函数
 */
void jy61p_ReceiveData(uint8_t RxData)
{
    uint8_t i, sum = 0;

    if (RxState == 0)
    {
        if (RxData == 0x55)
        {
            RxBuffer[RxIndex] = RxData;
            RxState = 1;
            RxIndex = 1;
        }
    }
    else if (RxState == 1)
    {
        if (RxData == 0x53)
        {
            RxBuffer[RxIndex] = RxData;
            RxState = 2;
            RxIndex = 2;
        }
    }
    else if (RxState == 2)
    {
        RxBuffer[RxIndex++] = RxData;
        if (RxIndex == 11)
        {
            for (i = 0; i < 10; i++)
            {
                sum = sum + RxBuffer[i];
            }
            if (sum == RxBuffer[10])
            {
                /* int16_t 解析有符号数据，0° 附近连续无跳变 */
                Roll  = ((int16_t) ((uint16_t) RxBuffer[3] << 8 | (uint16_t) RxBuffer[2])) / 32768.0f * 180.0f;
                Pitch = ((int16_t) ((uint16_t) RxBuffer[5] << 8 | (uint16_t) RxBuffer[4])) / 32768.0f * 180.0f;
                Yaw   = ((int16_t) ((uint16_t) RxBuffer[7] << 8 | (uint16_t) RxBuffer[6])) / 32768.0f * 180.0f;

                /* 解包裹：消除 ±180° 跳变 */
                Roll  = jy61p_Unwrap(Roll,  &prev_roll,  &wrap_roll);
                Pitch = jy61p_Unwrap(Pitch, &prev_pitch, &wrap_pitch);
                Yaw   = jy61p_Unwrap(Yaw,   &prev_yaw,   &wrap_yaw);

                /* 首次有效数据记录为零点 */
                if (!offset_ready)
                {
                    roll_offset  = Roll;
                    pitch_offset = Pitch;
                    yaw_offset   = Yaw;
                    offset_ready = 1;
                    first_reading = 0;
                }

                /* 软件相对归零 */
                Roll  -= roll_offset;
                Pitch -= pitch_offset;
                Yaw   -= yaw_offset;
            }
            RxState = 0;
            RxIndex = 0;
        }
    }
}
