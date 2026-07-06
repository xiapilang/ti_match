#ifndef __JY61P_H
#define __JY61P_H

#include "ti_msp_dl_config.h"

void jy61p_Init(void);
void jy61p_ReceiveData(uint8_t RxData);
void jy61p_ResetZero(void);

extern float Roll, Pitch, Yaw;

#endif
