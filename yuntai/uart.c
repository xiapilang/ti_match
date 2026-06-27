#include "uart.h"
#include "delay.h"
#include <string.h>

/* ========== 返回值缓冲区 ========== */
char g_motor_rx_buf[MOTOR_RX_BUF_SIZE];

/* ---------- 基础 UART 发送（保持不变） ---------- */

void UART_send_char(UART_Regs *uart, const uint8_t chr)
{
    DL_UART_transmitDataBlocking(uart, chr);
}

void UART_send_string(UART_Regs *uart, const char *str)
{
    while (*str) {
        UART_send_char(uart, (uint8_t) *str);
        str++;
    }
}

void UART_send_buffer(UART_Regs *uart, const uint8_t *buffer, uint16_t len)
{
    for (uint16_t i = 0; i < len; i++) {
        UART_send_char(uart, buffer[i]);
    }
}

/* ---------- UART0 调试口中断（保持不变） ---------- */

void PRINT_INST_IRQHandler()
{
    switch (DL_UART_getPendingInterrupt(PRINT_INST))
    {
    case DL_UART_IIDX_RX:
        {
            uint8_t rec = DL_UART_receiveData(PRINT_INST);
            UART_send_char(PRINT_INST, rec);
            break;
        }

    default:
        break;
    }
}

/* ========== 电机指令：构造 + 发送 ========== */

void motor_send_cmd(uint8_t cmd, const uint8_t *data, uint8_t len)
{
    uint8_t frame[256];
    uint8_t checksum;
    uint8_t i;

    frame[0] = 0xAA;
    frame[1] = 0x55;
    frame[2] = 0x01;       /* 设备地址 */
    frame[3] = cmd;
    frame[4] = len;

    for (i = 0; i < len; i++) {
        frame[5 + i] = data[i];
    }

    /* 校验和 = 地址 + 指令 + 长度 + 数据 */
    checksum = frame[2] + frame[3] + frame[4];
    for (i = 0; i < len; i++) {
        checksum += data[i];
    }
    frame[5 + len] = checksum;

    UART_send_buffer(DCC101v1_2_INST, frame, 6 + len);
}

/* ========== 极速轮询接收（直接寄存器访问，零 API 开销） ========== */

/**
 * @brief 发送指令后，轮询读取一行返回值（以 \n 结尾）。
 *
 * @param timeout_ms 最长等待时间
 * @return 0 = 收到完整一行，-1 = 超时
 */
int motor_read_line(uint32_t timeout_ms)
{
    uint16_t idx = 0;
    uint32_t elapsed;

    for (elapsed = 0; elapsed < timeout_ms; elapsed++) {
        /* 参照 oled-hardware-i2c：STAT & 0x04 判断 FIFO 空 */
        while (!(DCC101v1_2_INST->STAT & 0x00000004u)) {
            char c = (char)(DCC101v1_2_INST->RXDATA);

            if (c == '\n') {
                g_motor_rx_buf[idx] = '\0';
                return 0;
            }
            if (c != '\r' && idx < MOTOR_RX_BUF_SIZE - 1) {
                g_motor_rx_buf[idx++] = c;
            }
        }
        delay_ms(1);
    }

    g_motor_rx_buf[idx] = '\0';
    return -1;
}

/* ========== 返回值解析 ========== */

int motor_check_ok(void)
{
    if (g_motor_rx_buf[0] == '\0') {
        return -1;
    }
    if (strstr(g_motor_rx_buf, "ERR:")) {
        return 1;
    }
    if (strstr(g_motor_rx_buf, "OK")) {
        return 0;
    }
    return -1;
}

int motor_parse_offset(int32_t *offset_actual)
{
    char *p;
    int32_t val;

    if (g_motor_rx_buf[0] == '\0') {
        return -1;
    }

    p = strstr(g_motor_rx_buf, "offset:");
    if (!p) {
        return -1;
    }
    p += 7;  /* 跳过 "offset:" */

    val = 0;
    while (*p >= '0' && *p <= '9') {
        val = val * 10 + (int32_t)(*p - '0');
        p++;
    }

    *offset_actual = val;
    return 0;
}
