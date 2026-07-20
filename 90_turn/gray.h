#ifndef GRAY_H
#define GRAY_H

#include "ti_msp_dl_config.h"

extern uint8_t gray_value[8];       /* 8 路二值（0=白, 1=黑） */
extern float line_error_filtered;   /* 加权求和偏差 */

void gray_scan(void);
void calculate_line_error(void);

#endif
