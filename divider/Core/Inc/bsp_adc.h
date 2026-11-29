/**
  ******************************************************************************
  * @file    bsp_adc.h
  * @brief   ADC1 + TIM3 TRGO + DMA1_Ch1 circular ping-pong acquisition driver.
  ******************************************************************************
  */

#ifndef __BSP_ADC_H__
#define __BSP_ADC_H__

#ifdef __cplusplus
extern "C" {
#endif

#include "main.h"
#include <stdint.h>

#define BSP_ADC_SAMPLE_RATE_HZ   2000U
#define BSP_ADC_BLOCK_LEN        400U
#define BSP_ADC_DMA_BUF_LEN      (BSP_ADC_BLOCK_LEN * 2U)
#define BSP_ADC_NO_DATA_MS       600U

typedef enum {
    BSP_ADC_SRC_REAL = 0,
    BSP_ADC_SRC_SIM  = 1
} bsp_adc_source_t;

typedef struct {
    const uint16_t  *samples;      /* Pointer to 400-sample stable copy */
    uint16_t         len;          /* Sample count (400) */
    uint32_t         block_seq;    /* Monotonic block sequence number */
    uint32_t         timestamp_ms; /* HAL_GetTick() when block completed */
    uint32_t         range_epoch;  /* Locked range epoch at block capture */
    uint8_t          cmd_range;    /* Locked command range (0=LV direct) */
    bsp_adc_source_t source;       /* REAL_ADC or SIM */
    uint8_t          overrun;      /* 1 if DMA overwrote unconsumed half */
    uint8_t          settling;     /* 1 if captured during range settling */
} bsp_adc_block_t;

typedef struct {
    uint32_t half_cplt_cnt;
    uint32_t full_cplt_cnt;
    uint32_t overrun_cnt;
    uint32_t adc_err_cnt;
    uint32_t last_block_ms;
    uint16_t vdda_vrefint_mv;
    uint8_t  running;
} bsp_adc_stats_t;

void BSP_ADC_Init(void);
HAL_StatusTypeDef BSP_ADC_Start(void);
void BSP_ADC_Stop(void);

/* Returns 1 if a new 400-point block is ready, 0 otherwise */
uint8_t BSP_ADC_PollBlock(bsp_adc_block_t *out_blk);

/* Range & settling coordination for future range_control state machine */
void BSP_ADC_SetRangeContext(uint32_t range_epoch, uint8_t cmd_range, uint8_t settling);
void BSP_ADC_FlushPending(void);

/* Measures internal VREFINT (Ch17, 239.5 cycles) and estimates VDDA in mV */
HAL_StatusTypeDef BSP_ADC_MeasureVrefintMv(uint16_t *vdda_mv_out);

void BSP_ADC_GetStats(bsp_adc_stats_t *out_stats);
void BSP_ADC_ResetStats(void);

#ifdef __cplusplus
}
#endif

#endif /* __BSP_ADC_H__ */
