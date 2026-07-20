#include "gray.h"
#include "tracking.h"

uint8_t gray_value[8];
float   line_error_filtered = 0.0f;

/* 循迹权重（与 xiaoche/modian_car 完全一致） */
static const int weight[8] = FOLLOWLINE_WEIGHT_VALUES;

/* ========== 8 路 GPIO 数字量扫描 ========== */
void gray_scan(void)
{
    for (uint8_t ch = 0; ch < 8; ch++)
    {
        /* CD4051 选通 */
        if (ch & 0x01) DL_GPIO_setPins(GREY_PORT, GREY_AD0_PIN);
        else           DL_GPIO_clearPins(GREY_PORT, GREY_AD0_PIN);
        if (ch & 0x02) DL_GPIO_setPins(GREY_PORT, GREY_AD1_PIN);
        else           DL_GPIO_clearPins(GREY_PORT, GREY_AD1_PIN);
        if (ch & 0x04) DL_GPIO_setPins(GREY_PORT, GREY_AD2_PIN);
        else           DL_GPIO_clearPins(GREY_PORT, GREY_AD2_PIN);

        delay_cycles(GRAY_CHANNEL_SETTLE_CYCLES);

        gray_value[ch] = DL_GPIO_readPins(GREY_PORT, GREY_OUT_PIN) ? 1 : 0;
    }
}

/* ========== 加权求和（与 xiaoche 一致） ========== */
void calculate_line_error(void)
{
    int bias = 0, black = 0;

    for (int i = 0; i < 8; i++)
    {
        if (gray_value[i]) { bias += weight[i]; black++; }
    }

    if (black == 0) line_error_filtered = 0.0f;
    else            line_error_filtered = (float)bias / (float)black;
}
