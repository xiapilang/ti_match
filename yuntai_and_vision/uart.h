#ifndef UART_H
#define UART_H

#include "ti_msp_dl_config.h"
#include <stdint.h>

/* ========== 电机指令 ========== */

#define MOTOR_RX_BUF_SIZE  128
#define MOTOR_ADDR          0x01     /* 电机设备地址 */

/**
 * @brief 构造并发送 DCC 协议帧到指定 UART
 *
 * 帧格式: 0xAA 0x55 | 地址 | cmd | len | data[len] | checksum
 */
void motor_send_cmd(UART_Regs *uart, uint8_t cmd,
                    const uint8_t *data, uint8_t len);

/**
 * @brief 轮询读取一行返回值（以 \n 结尾）
 * @param uart       目标 UART 实例
 * @param timeout_ms 最长等待 ms
 * @return 0=收到完整一行, -1=超时
 */
int  motor_read_line(UART_Regs *uart, uint32_t timeout_ms);

/** 解析返回的 "offset:xxxxx" */
int  motor_parse_offset(int32_t *offset);

/** 检查返回值含 "OK" */
int  motor_check_ok(void);

/** 全局返回值缓冲区 */
extern char g_motor_rx_buf[MOTOR_RX_BUF_SIZE];

/* ========== 泰山派 UART3 轮询 ========== */

void taishanpi_poll(void);

extern volatile int16_t  dx_raw;    /* X偏移, 0.1mm, 供云台读取 */
extern volatile int16_t  dy_raw;    /* Y偏移, 0.1mm, 供云台读取 */
extern volatile uint16_t rx_cnt;    /* 收到总字节数 */

#endif
