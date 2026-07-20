#include "ti_msp_dl_config.h"
#include "jy61p.h"

static uint8_t RxBuffer[11];
static volatile uint8_t RxState = 0;
static uint8_t RxIndex = 0;
volatile float Roll, Pitch, Yaw;
volatile float Yaw_g;

static float roll_offset, pitch_offset, yaw_offset;
static uint8_t offset_ready;
static float prev_roll, prev_pitch, prev_yaw;
static float wrap_roll, wrap_pitch, wrap_yaw;
static uint8_t first_reading = 1;

static float jy61p_Unwrap(float raw, float *prev, float *wrap)
{
    float diff;
    if (first_reading) { *prev = raw; *wrap = 0; return raw; }
    diff = raw - *prev;
    if (diff > 180.0f)       *wrap -= 360.0f;
    else if (diff < -180.0f) *wrap += 360.0f;
    *prev = raw;
    return raw + *wrap;
}

void jy61p_Init(void)
{
    DL_UART_enableInterrupt(JY61P_INST, DL_UART_INTERRUPT_RX);
    NVIC_ClearPendingIRQ(JY61P_INST_INT_IRQN);
    NVIC_EnableIRQ(JY61P_INST_INT_IRQN);
    DL_UART_clearInterruptStatus(JY61P_INST, DL_UART_INTERRUPT_RX);
}

void UART0_IRQHandler(void)
{
    uint8_t RxData = (uint8_t)(JY61P_INST->RXDATA);
    uint8_t i, sum = 0;

    if (RxState == 0) {
        if (RxData == 0x55) { RxBuffer[0] = 0x55; RxState = 1; RxIndex = 1; }
    }
    else if (RxState == 1) {
        if (RxData == 0x53) {
            RxBuffer[1] = 0x53; RxState = 2; RxIndex = 2;
        } else {
            RxState = 0; RxIndex = 0;
        }
    }
    else if (RxState == 2) {
        RxBuffer[RxIndex++] = RxData;
        if (RxIndex == 11) {
            for (i = 0; i < 10; i++) sum += RxBuffer[i];
            if (sum == RxBuffer[10]) {
                float r = ((int16_t)((uint16_t)RxBuffer[3] << 8 | RxBuffer[2])) / 32768.0f * 180.0f;
                float p = ((int16_t)((uint16_t)RxBuffer[5] << 8 | RxBuffer[4])) / 32768.0f * 180.0f;
                float y = ((int16_t)((uint16_t)RxBuffer[7] << 8 | RxBuffer[6])) / 32768.0f * 180.0f;
                Roll  = jy61p_Unwrap(r, &prev_roll,  &wrap_roll);
                Pitch = jy61p_Unwrap(p, &prev_pitch, &wrap_pitch);
                Yaw   = jy61p_Unwrap(y, &prev_yaw,   &wrap_yaw);
                if (!offset_ready) {
                    roll_offset = Roll; pitch_offset = Pitch; yaw_offset = Yaw;
                    offset_ready = 1; first_reading = 0;
                }
                Roll -= roll_offset; Pitch -= pitch_offset; Yaw -= yaw_offset;
            }
            RxState = 0; RxIndex = 0;
        }
    }
}

void jy61p_ResetZero(void)
{
    offset_ready = 0; first_reading = 1;
    wrap_roll = wrap_pitch = wrap_yaw = 0;
}
