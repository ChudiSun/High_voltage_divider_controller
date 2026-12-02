/**
  ******************************************************************************
  * @file    adc_debug.h
  * @brief   Lightweight USART2 debug console + Keil Watch live-debug variables.
  ******************************************************************************
  */

#ifndef __ADC_DEBUG_H__
#define __ADC_DEBUG_H__

#ifdef __cplusplus
extern "C" {
#endif

#include "measurement.h"
#include <stdint.h>

#define DBG_CYCLE_PREVIEW_LEN 40U /* 1 full 50 Hz cycle at 2 kS/s */

/* Keil Watch 1 live-inspection variables (enable Periodic Window Update) */
extern volatile meas_result_t   g_dbg_last_meas;
extern volatile meas_result_t   g_dbg_sim_sine;
extern volatile meas_result_t   g_dbg_sim_clipped;
extern volatile bsp_adc_stats_t g_dbg_adc_stats;
extern volatile calib_cfg_t     g_dbg_cal;
extern volatile uint16_t        g_dbg_cycle_preview[DBG_CYCLE_PREVIEW_LEN];
extern volatile uint32_t        g_dbg_live_tick_ms;

/* Keil Watch 1 writable command flags (works without USB-to-TTL / UART) */
extern volatile uint8_t g_dbg_cmd_sim;         /* Write 1 to run SIM self-test (auto-clears) */
extern volatile uint8_t g_dbg_cmd_vrefint;     /* Write 1 to sample VREFINT (auto-clears) */
extern volatile uint8_t g_dbg_cmd_pause;       /* Write 1=pause ADC+TIM3, 0=resume */
extern volatile uint8_t g_dbg_cmd_reset_stats; /* Write 1 to clear DMA stats (auto-clears) */

void ADC_Debug_Init(void);
void ADC_Debug_Task(void);

#ifdef __cplusplus
}
#endif

#endif /* __ADC_DEBUG_H__ */
