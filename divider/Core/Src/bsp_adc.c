/**
  ******************************************************************************
  * @file    bsp_adc.c
  * @brief   ADC1 + TIM3 TRGO + DMA1_Ch1 circular ping-pong acquisition driver.
  ******************************************************************************
  */

#include "bsp_adc.h"
#include "adc.h"
#include "tim.h"
#include <string.h>

typedef struct {
    uint32_t block_seq;
    uint32_t timestamp_ms;
    uint32_t range_epoch;
    uint8_t  cmd_range;
    uint8_t  settling;
} block_meta_t;

static uint16_t s_dma_buf[BSP_ADC_DMA_BUF_LEN];
static uint16_t s_work_buf[BSP_ADC_BLOCK_LEN];

static volatile uint8_t  s_pending_mask = 0U;   /* bit0=first half, bit1=second half */
static volatile uint8_t  s_overrun_mask = 0U;   /* latched overrun per half */
static volatile uint32_t s_block_seq    = 0U;
static volatile uint32_t s_range_epoch  = 0U;
static volatile uint8_t  s_cmd_range    = 0U;
static volatile uint8_t  s_settling     = 0U;

static volatile block_meta_t    s_meta[2];
static volatile bsp_adc_stats_t s_stats;

static inline uint32_t enter_critical(void)
{
    uint32_t primask = __get_PRIMASK();
    __disable_irq();
    return primask;
}

static inline void exit_critical(uint32_t primask)
{
    if (primask == 0U)
    {
        __enable_irq();
    }
}

static void on_half_complete(uint8_t half_idx)
{
    uint8_t bit = (uint8_t)(1U << half_idx);
    uint32_t now_ms = HAL_GetTick();

    /* Toggle PB12 every 400 samples (0.2 s) to verify 2 kS/s hardware pacing */
    HAL_GPIO_TogglePin(DBG_TIMING_GPIO_Port, DBG_TIMING_Pin);

    if (half_idx == 0U)
    {
        s_stats.half_cplt_cnt++;
    }
    else
    {
        s_stats.full_cplt_cnt++;
    }
    s_stats.last_block_ms = now_ms;

    if ((s_pending_mask & bit) != 0U)
    {
        s_overrun_mask |= bit;
        s_stats.overrun_cnt++;
    }

    s_block_seq++;
    s_meta[half_idx].block_seq    = s_block_seq;
    s_meta[half_idx].timestamp_ms = now_ms;
    s_meta[half_idx].range_epoch  = s_range_epoch;
    s_meta[half_idx].cmd_range    = s_cmd_range;
    s_meta[half_idx].settling     = s_settling;
    s_pending_mask |= bit;
}

void BSP_ADC_Init(void)
{
    memset(s_dma_buf, 0, sizeof(s_dma_buf));
    memset(s_work_buf, 0, sizeof(s_work_buf));
    memset((void *)&s_stats, 0, sizeof(s_stats));
    s_pending_mask = 0U;
    s_overrun_mask = 0U;
    s_block_seq    = 0U;
}

HAL_StatusTypeDef BSP_ADC_Start(void)
{
    HAL_StatusTypeDef st;

    if (s_stats.running != 0U)
    {
        return HAL_OK;
    }

    BSP_ADC_FlushPending();

    /* 1. Self-calibrate ADC1 while stopped, then wait briefly for ADON settle */
    st = HAL_ADCEx_Calibration_Start(&hadc1);
    if (st != HAL_OK)
    {
        return st;
    }
    HAL_Delay(2U);

    /* 2. Arm ADC1 + DMA1_Ch1 circular transfer before starting TIM3 TRGO */
    st = HAL_ADC_Start_DMA(&hadc1, (uint32_t *)s_dma_buf, BSP_ADC_DMA_BUF_LEN);
    if (st != HAL_OK)
    {
        return st;
    }

    /* 3. Start TIM3 TRGO (2 kHz update events) */
    st = HAL_TIM_Base_Start(&htim3);
    if (st != HAL_OK)
    {
        (void)HAL_ADC_Stop_DMA(&hadc1);
        return st;
    }

    s_stats.last_block_ms = HAL_GetTick();
    s_stats.running = 1U;
    return HAL_OK;
}

void BSP_ADC_Stop(void)
{
    (void)HAL_TIM_Base_Stop(&htim3);
    (void)HAL_ADC_Stop_DMA(&hadc1);
    s_stats.running = 0U;
}

void BSP_ADC_SetRangeContext(uint32_t range_epoch, uint8_t cmd_range, uint8_t settling)
{
    uint32_t primask = enter_critical();
    s_range_epoch = range_epoch;
    s_cmd_range   = cmd_range;
    s_settling    = settling;
    exit_critical(primask);
}

void BSP_ADC_FlushPending(void)
{
    uint32_t primask = enter_critical();
    s_pending_mask = 0U;
    s_overrun_mask = 0U;
    exit_critical(primask);
}

uint8_t BSP_ADC_PollBlock(bsp_adc_block_t *out_blk)
{
    uint8_t half_idx;
    uint8_t bit;
    uint32_t primask;
    uint32_t seq_before;
    uint8_t overrun_flag;
    block_meta_t meta;

    if (out_blk == NULL)
    {
        return 0U;
    }

    primask = enter_critical();
    if ((s_pending_mask & 0x01U) != 0U)
    {
        half_idx = 0U;
    }
    else if ((s_pending_mask & 0x02U) != 0U)
    {
        half_idx = 1U;
    }
    else
    {
        exit_critical(primask);
        return 0U;
    }
    bit = (uint8_t)(1U << half_idx);
    meta = s_meta[half_idx];
    overrun_flag = ((s_overrun_mask & bit) != 0U) ? 1U : 0U;
    seq_before = meta.block_seq;
    exit_critical(primask);

    /* Copy 400 samples (800 bytes) with IRQs enabled, then verify no overwrite occurred */
    memcpy(s_work_buf,
           &s_dma_buf[(uint32_t)half_idx * BSP_ADC_BLOCK_LEN],
           BSP_ADC_BLOCK_LEN * sizeof(uint16_t));

    primask = enter_critical();
    if (s_meta[half_idx].block_seq != seq_before || (s_overrun_mask & bit) != 0U)
    {
        overrun_flag = 1U;
    }
    s_pending_mask &= (uint8_t)(~bit);
    s_overrun_mask &= (uint8_t)(~bit);
    exit_critical(primask);

    out_blk->samples      = s_work_buf;
    out_blk->len          = BSP_ADC_BLOCK_LEN;
    out_blk->block_seq    = meta.block_seq;
    out_blk->timestamp_ms = meta.timestamp_ms;
    out_blk->range_epoch  = meta.range_epoch;
    out_blk->cmd_range    = meta.cmd_range;
    out_blk->source       = BSP_ADC_SRC_REAL;
    out_blk->overrun      = overrun_flag;
    out_blk->settling     = meta.settling;
    return 1U;
}

HAL_StatusTypeDef BSP_ADC_MeasureVrefintMv(uint16_t *vdda_mv_out)
{
    ADC_ChannelConfTypeDef sConfig = {0};
    HAL_StatusTypeDef st = HAL_OK;
    uint8_t was_running = s_stats.running;
    uint32_t sum = 0U;
    const uint32_t samples_cnt = 8U;

    if (vdda_mv_out == NULL)
    {
        return HAL_ERROR;
    }

    if (was_running != 0U)
    {
        BSP_ADC_Stop();
    }

    /* Temporarily switch ADC1 to software trigger to sample internal Ch17 (VREFINT) */
    hadc1.Init.ExternalTrigConv = ADC_SOFTWARE_START;
    st = HAL_ADC_Init(&hadc1);
    if (st == HAL_OK)
    {
        st = HAL_ADCEx_Calibration_Start(&hadc1);
    }
    if (st == HAL_OK)
    {
        HAL_Delay(2U);
        sConfig.Channel      = ADC_CHANNEL_VREFINT;
        sConfig.Rank         = ADC_REGULAR_RANK_1;
        /* F103 datasheet TS_vrefint max = 17.1 us -> 239.5 cycles (~20 us @ 12 MHz) */
        sConfig.SamplingTime = ADC_SAMPLETIME_239CYCLES_5;
        st = HAL_ADC_ConfigChannel(&hadc1, &sConfig);
    }

    if (st == HAL_OK)
    {
        for (uint32_t i = 0U; i < samples_cnt; i++)
        {
            if (HAL_ADC_Start(&hadc1) != HAL_OK)
            {
                st = HAL_ERROR;
                break;
            }
            if (HAL_ADC_PollForConversion(&hadc1, 20U) != HAL_OK)
            {
                (void)HAL_ADC_Stop(&hadc1);
                st = HAL_TIMEOUT;
                break;
            }
            sum += HAL_ADC_GetValue(&hadc1);
            (void)HAL_ADC_Stop(&hadc1);
        }
    }

    if (st == HAL_OK && sum > 0U)
    {
        uint32_t avg_raw = (sum + (samples_cnt / 2U)) / samples_cnt;
        /* STM32F103 typical VREFINT = 1.20 V (no factory cal byte on F103) */
        uint32_t vdda_mv = (1200UL * 4095UL + (avg_raw / 2U)) / avg_raw;
        *vdda_mv_out = (uint16_t)vdda_mv;
        s_stats.vdda_vrefint_mv = (uint16_t)vdda_mv;
    }

    /* Restore CubeMX PA0 + TIM3_TRGO configuration */
    MX_ADC1_Init();

    if (was_running != 0U)
    {
        (void)BSP_ADC_Start();
    }

    return st;
}

void BSP_ADC_GetStats(bsp_adc_stats_t *out_stats)
{
    uint32_t primask;
    if (out_stats == NULL)
    {
        return;
    }
    primask = enter_critical();
    *out_stats = s_stats;
    exit_critical(primask);
}

void BSP_ADC_ResetStats(void)
{
    uint32_t primask = enter_critical();
    uint8_t running = s_stats.running;
    uint16_t vdda_mv = s_stats.vdda_vrefint_mv;
    memset((void *)&s_stats, 0, sizeof(s_stats));
    s_stats.running = running;
    s_stats.vdda_vrefint_mv = vdda_mv;
    s_stats.last_block_ms = HAL_GetTick();
    exit_critical(primask);
}

/* HAL DMA callbacks ---------------------------------------------------------*/
void HAL_ADC_ConvHalfCpltCallback(ADC_HandleTypeDef *hadc)
{
    if (hadc->Instance == ADC1)
    {
        on_half_complete(0U);
    }
}

void HAL_ADC_ConvCpltCallback(ADC_HandleTypeDef *hadc)
{
    if (hadc->Instance == ADC1)
    {
        on_half_complete(1U);
    }
}

void HAL_ADC_ErrorCallback(ADC_HandleTypeDef *hadc)
{
    if (hadc->Instance == ADC1)
    {
        s_stats.adc_err_cnt++;
    }
}
