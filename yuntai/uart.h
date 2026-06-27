#ifndef UART_H
#define UART_H

#include "ti_msp_dl_config.h"
#include <stdint.h>

void UART_send_string(UART_Regs *uart, const char *str);
void UART_send_char(UART_Regs *uart, const uint8_t chr);
void UART_send_buffer(UART_Regs *uart, const uint8_t *buffer, uint16_t len);

/* ========== 电机 UART 指令（轮询方式） ========== */

#define MOTOR_RX_BUF_SIZE  128

/**
 * @brief 构造并发送一帧电机指令
 *
 * 帧格式: 0xAA 0x55 + 地址(0x01) + cmd + len + data[len] + checksum
 */
void motor_send_cmd(uint8_t cmd, const uint8_t *data, uint8_t len);

/**
 * @brief 发送指令后，轮询读取一行返回值到缓冲区。
 *
 * @param timeout_ms 最长等待时间 (ms)，0 表示立即返回
 * @return 0 = 收到完整一行（含 \n），-1 = 超时
 */
int motor_read_line(uint32_t timeout_ms);

/** 存放最近一次读到的返回值（以 \0 结尾） */
extern char g_motor_rx_buf[MOTOR_RX_BUF_SIZE];

/**
 * @brief 检查 g_motor_rx_buf 中是否含 "OK"（不含 "ERR:"）
 * @return 0 = OK, 1 = ERR, -1 = 缓冲区空
 */
int motor_check_ok(void);

/**
 * @brief 从 g_motor_rx_buf 解析 "offset:xxxxx"
 * @param offset_actual 输出实际脉冲数
 * @return 0 = 成功, -1 = 未找到
 */
int motor_parse_offset(int32_t *offset_actual);

#endif /* UART_H */
