/**
  ******************************************************************************
  * @file    adc_debug.h
  * @brief   Lightweight USART2 hardware-debug console & CSV logger for M2/M3.
  ******************************************************************************
  */

#ifndef __ADC_DEBUG_H__
#define __ADC_DEBUG_H__

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>

void ADC_Debug_Init(void);
void ADC_Debug_Task(void);

#ifdef __cplusplus
}
#endif

#endif /* __ADC_DEBUG_H__ */
