#include "uart.h"
#include "clock.h"
#include <string.h>

/* ========== 电机返回值缓冲区 ========== */
char g_motor_rx_buf[MOTOR_RX_BUF_SIZE];

/* ========== 泰山派接收缓冲区 ========== */
volatile int16_t  dx_raw = 0;
volatile int16_t  dy_raw = 0;
volatile uint16_t rx_cnt = 0;
static uint8_t  rx_buf[5];
static uint8_t  rx_idx = 0;

/* ========== 基础 UART 发送 ========== */

static void uart_send_char(UART_Regs *uart, uint8_t chr)
{
    DL_UART_transmitDataBlocking(uart, chr);
}

static void uart_send_buffer(UART_Regs *uart,
                              const uint8_t *buf, uint16_t len)
{
    for (uint16_t i = 0; i < len; i++)
        uart_send_char(uart, buf[i]);
}

/* ========== 电机指令 ========== */

void motor_send_cmd(UART_Regs *uart, uint8_t cmd,
                    const uint8_t *data, uint8_t len)
{
    uint8_t frame[256];
    uint8_t ck;

    frame[0] = 0xAA;
    frame[1] = 0x55;
    frame[2] = MOTOR_ADDR;
    frame[3] = cmd;
    frame[4] = len;
    for (uint8_t i = 0; i < len; i++)
        frame[5 + i] = data[i];

    ck = MOTOR_ADDR + cmd + len;
    for (uint8_t i = 0; i < len; i++)
        ck += data[i];
    frame[5 + len] = ck;

    uart_send_buffer(uart, frame, 6 + len);
}

int motor_read_line(UART_Regs *uart, uint32_t timeout_ms)
{
    uint16_t idx = 0;
    for (uint32_t t = 0; t < timeout_ms; t++) {
        while (!(uart->STAT & 0x00000004u)) {
            char c = (char)(uart->RXDATA);
            if (c == '\n') {
                g_motor_rx_buf[idx] = '\0';
                return 0;
            }
            if (c != '\r' && idx < MOTOR_RX_BUF_SIZE - 1)
                g_motor_rx_buf[idx++] = c;
        }
        /* 等 1ms 期间持续读泰山派 UART3，防止 FIFO 溢出 */
        {
            uint32_t start = tick_ms;
            while (tick_ms - start < 1) {
                taishanpi_poll();
            }
        }
    }
    g_motor_rx_buf[idx] = '\0';
    return -1;
}

int motor_check_ok(void)
{
    if (g_motor_rx_buf[0] == '\0') return -1;
    if (strstr(g_motor_rx_buf, "ERR:"))  return 1;
    if (strstr(g_motor_rx_buf, "OK"))    return 0;
    return -1;
}

int motor_parse_offset(int32_t *offset)
{
    if (g_motor_rx_buf[0] == '\0') return -1;
    char *p = strstr(g_motor_rx_buf, "offset:");
    if (!p) return -1;
    p += 7;
    int32_t val = 0;
    while (*p >= '0' && *p <= '9') {
        val = val * 10 + (int32_t)(*p - '0');
        p++;
    }
    *offset = val;
    return 0;
}

/* ========== 泰山派 UART3 轮询 ========== */

void taishanpi_poll(void)
{
    int loops = 0;
    while (loops < 20) {
        if (taishanpi_INST->STAT & 0x00000004u) break;
        uint8_t byte = (uint8_t)(taishanpi_INST->RXDATA);
        rx_cnt++;

        if (byte == 0xA5 && rx_idx == 0) {
            rx_buf[0] = byte;
            rx_idx = 1;
        } else if (rx_idx > 0 && rx_idx < 5) {
            rx_buf[rx_idx] = byte;
            rx_idx++;
        }
        if (rx_idx >= 5 && rx_buf[0] == 0xA5) {
            dx_raw = (int16_t)(rx_buf[1] | (rx_buf[2] << 8));
            dy_raw = (int16_t)(rx_buf[3] | (rx_buf[4] << 8));
            rx_idx = 0;
        }
        loops++;
    }
}
