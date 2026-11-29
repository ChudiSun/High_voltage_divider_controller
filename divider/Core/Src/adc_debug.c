/**
  ******************************************************************************
  * @file    adc_debug.c
  * @brief   Lightweight USART2 hardware-debug console & CSV logger for M2/M3.
  ******************************************************************************
  */

#include "adc_debug.h"
#include "bsp_adc.h"
#include "measurement.h"
#include "usart.h"
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#define DBG_RX_QUEUE_SIZE 16U
#define DBG_LOG_BUF_SIZE  192U

static calib_cfg_t s_cal;
static uint16_t    s_sim_buf[BSP_ADC_BLOCK_LEN];

static uint8_t          s_rx_byte = 0U;
static volatile uint8_t s_rx_q[DBG_RX_QUEUE_SIZE];
static volatile uint8_t s_rx_head = 0U;
static volatile uint8_t s_rx_tail = 0U;

static uint8_t  s_stream_mode   = 1U;  /* 0=muted, 1=1Hz summary, 2=every 0.2s block */
static uint8_t  s_dump_next_csv = 0U;
static uint32_t s_last_print_ms = 0U;
static uint32_t s_last_led_ms   = 0U;
static uint32_t s_last_blk_ms   = 0U;
static uint8_t  s_fault_latched = 0U;

static void dbg_printf(const char *fmt, ...)
{
    char buf[DBG_LOG_BUF_SIZE];
    va_list args;
    int len;

    va_start(args, fmt);
    len = vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);

    if (len > 0)
    {
        uint16_t tx_len = (len < (int)sizeof(buf)) ? (uint16_t)len : (uint16_t)(sizeof(buf) - 1U);
        (void)HAL_UART_Transmit(&huart2, (uint8_t *)buf, tx_len, 50U);
    }
}

static void print_help(void)
{
    dbg_printf("\r\n=== F103 ADC1+TIM3+DMA Debug Console (USART2 115200 8N1) ===\r\n");
    dbg_printf("Commands:\r\n");
    dbg_printf("  h / ? : Show this help & calibration config\r\n");
    dbg_printf("  m     : Cycle log rate (1Hz -> 5Hz(0.2s) -> Muted)\r\n");
    dbg_printf("  d     : Dump next 400-pt block as CSV (idx,code,mv)\r\n");
    dbg_printf("  s     : Run SIM software-injection test (50Hz 2Vpp + Clipped)\r\n");
    dbg_printf("  b     : Toggle 1.65V bias-drift check (currently %s)\r\n",
               s_cal.check_bias_drift ? "ON" : "OFF");
    dbg_printf("  v     : Measure internal VREFINT (Ch17) -> estimate VDDA\r\n");
    dbg_printf("  p     : Pause / Resume TIM3+ADC1+DMA\r\n");
    dbg_printf("  r     : Reset DMA stats & counters\r\n");
    dbg_printf("Config: Vref=%.3fV a=%.3f K0=%.3f Fs=%uHz N=%u\r\n",
               s_cal.vref_v, s_cal.frontend_gain_a, s_cal.k_range[0],
               BSP_ADC_SAMPLE_RATE_HZ, BSP_ADC_BLOCK_LEN);
}

static void print_result_line(const meas_result_t *res, const bsp_adc_stats_t *st)
{
    dbg_printf("[MEAS] seq=%lu src=%s min=%u max=%u mean=%.1f Vdc=%.4fV Vac=%.4fV Vout=%.4fV clip=%u ovr=%lu flt=0x%04X ok=%u\r\n",
               (unsigned long)res->block_seq,
               (res->source == BSP_ADC_SRC_SIM) ? "SIM" : "ADC",
               res->min_code,
               res->max_code,
               res->mean_code,
               res->mean_adc_v,
               res->rms_adc_ac_v,
               res->rms_hv_v,
               res->clip_cnt,
               (unsigned long)st->overrun_cnt,
               res->fault_flags,
               res->valid);
}

static void dump_block_csv(const bsp_adc_block_t *blk)
{
    dbg_printf("# CSV_START seq=%lu fs=%uHz n=%u vref=%.3fV\r\n",
               (unsigned long)blk->block_seq,
               BSP_ADC_SAMPLE_RATE_HZ,
               blk->len,
               s_cal.vref_v);
    dbg_printf("idx,code,mv\r\n");

    for (uint16_t i = 0U; i < blk->len; i++)
    {
        uint32_t mv_x10 = ((uint32_t)blk->samples[i] * (uint32_t)(s_cal.vref_v * 1000.0f) * 10U + 2047U) / 4095U;
        dbg_printf("%u,%u,%lu.%lu\r\n",
                   i,
                   blk->samples[i],
                   (unsigned long)(mv_x10 / 10U),
                   (unsigned long)(mv_x10 % 10U));
    }

    dbg_printf("# CSV_END seq=%lu\r\n", (unsigned long)blk->block_seq);
    /* Discard any DMA block buffered while UART was busy dumping 400 lines */
    BSP_ADC_FlushPending();
}

static void run_sim_self_test(void)
{
    bsp_adc_block_t sim_blk;
    meas_result_t res;
    bsp_adc_stats_t st;

    BSP_ADC_GetStats(&st);

    /* Case 1: 50 Hz, 2.0 Vpp, +1.65 V bias -> expected Vac_rms ~ 0.7071 V */
    Measurement_GenerateSimSine(s_sim_buf, BSP_ADC_BLOCK_LEN,
                                s_cal.vref_v, 1.650f, 2.000f,
                                50.0f, (float)BSP_ADC_SAMPLE_RATE_HZ);
    memset(&sim_blk, 0, sizeof(sim_blk));
    sim_blk.samples   = s_sim_buf;
    sim_blk.len       = BSP_ADC_BLOCK_LEN;
    sim_blk.block_seq = 1U;
    sim_blk.source    = BSP_ADC_SRC_SIM;

    Measurement_ProcessBlock(&sim_blk, &s_cal, 0U, &res);
    dbg_printf("[SIM1 50Hz 2Vpp] exp_Vac=0.7071V -> ");
    print_result_line(&res, &st);

    /* Case 2: Clipped waveform -> expected fault=FAULT_CLIPPING(0x0002), valid=0 */
    Measurement_GenerateSimClipped(s_sim_buf, BSP_ADC_BLOCK_LEN);
    sim_blk.block_seq = 2U;
    Measurement_ProcessBlock(&sim_blk, &s_cal, 0U, &res);
    dbg_printf("[SIM2 Clipped]   exp_flt=0x0002 -> ");
    print_result_line(&res, &st);
}

static uint8_t pop_rx_cmd(uint8_t *cmd_out)
{
    if (s_rx_head == s_rx_tail)
    {
        return 0U;
    }
    *cmd_out = s_rx_q[s_rx_tail];
    s_rx_tail = (uint8_t)((s_rx_tail + 1U) % DBG_RX_QUEUE_SIZE);
    return 1U;
}

static void handle_command(uint8_t cmd)
{
    bsp_adc_stats_t st;
    uint16_t vdda_mv = 0U;

    switch (cmd)
    {
    case 'h':
    case 'H':
    case '?':
        print_help();
        break;

    case 'm':
    case 'M':
        s_stream_mode = (uint8_t)((s_stream_mode + 1U) % 3U);
        dbg_printf("[CMD] stream_mode=%u (%s)\r\n",
                   s_stream_mode,
                   (s_stream_mode == 0U) ? "MUTED" :
                   ((s_stream_mode == 1U) ? "1Hz" : "0.2s_FAST"));
        break;

    case 'd':
    case 'D':
        s_dump_next_csv = 1U;
        dbg_printf("[CMD] Armed CSV dump for next 400-pt block...\r\n");
        break;

    case 's':
    case 'S':
        run_sim_self_test();
        break;

    case 'b':
    case 'B':
        s_cal.check_bias_drift = (s_cal.check_bias_drift == 0U) ? 1U : 0U;
        dbg_printf("[CMD] bias_drift_check=%s\r\n", s_cal.check_bias_drift ? "ON" : "OFF");
        break;

    case 'v':
    case 'V':
        if (BSP_ADC_MeasureVrefintMv(&vdda_mv) == HAL_OK)
        {
            dbg_printf("[CMD] VREFINT estimated VDDA = %u mV (note: F103 nominal Vrefint=1.20V)\r\n",
                       vdda_mv);
        }
        else
        {
            dbg_printf("[CMD] VREFINT measurement failed\r\n");
        }
        break;

    case 'p':
    case 'P':
        BSP_ADC_GetStats(&st);
        if (st.running != 0U)
        {
            BSP_ADC_Stop();
            dbg_printf("[CMD] ADC+TIM3 PAUSED\r\n");
        }
        else
        {
            if (BSP_ADC_Start() == HAL_OK)
            {
                s_last_blk_ms = HAL_GetTick();
                dbg_printf("[CMD] ADC+TIM3 RESUMED\r\n");
            }
            else
            {
                dbg_printf("[CMD] ADC+TIM3 RESUME FAILED\r\n");
            }
        }
        break;

    case 'r':
    case 'R':
        BSP_ADC_ResetStats();
        s_fault_latched = 0U;
        dbg_printf("[CMD] Stats reset\r\n");
        break;

    case '\r':
    case '\n':
        break;

    default:
        dbg_printf("[CMD] Unknown '%c' (press 'h' for help)\r\n", cmd);
        break;
    }
}

void ADC_Debug_Init(void)
{
    uint16_t boot_vdda_mv = 0U;

    Measurement_InitDefaultCalib(&s_cal);
    BSP_ADC_Init();

    if (BSP_ADC_MeasureVrefintMv(&boot_vdda_mv) == HAL_OK)
    {
        /* Keep default 3.300V unless user explicitly updates calibration, just log estimate */
        dbg_printf("\r\n[BOOT] VREFINT est VDDA=%u mV\r\n", boot_vdda_mv);
    }

    if (BSP_ADC_Start() != HAL_OK)
    {
        dbg_printf("[BOOT] ERROR: BSP_ADC_Start failed!\r\n");
    }

    s_last_print_ms = HAL_GetTick();
    s_last_led_ms   = s_last_print_ms;
    s_last_blk_ms   = s_last_print_ms;

    print_help();
    (void)HAL_UART_Receive_IT(&huart2, &s_rx_byte, 1U);
}

void ADC_Debug_Task(void)
{
    uint8_t cmd;
    bsp_adc_block_t blk;
    meas_result_t res;
    bsp_adc_stats_t st;
    uint32_t now_ms = HAL_GetTick();

    while (pop_rx_cmd(&cmd) != 0U)
    {
        handle_command(cmd);
    }

    if (BSP_ADC_PollBlock(&blk) != 0U)
    {
        s_last_blk_ms = now_ms;
        BSP_ADC_GetStats(&st);
        Measurement_ProcessBlock(&blk, &s_cal, 0U, &res);
        s_fault_latched = (res.valid == 0U) ? 1U : 0U;

        if (s_dump_next_csv != 0U)
        {
            s_dump_next_csv = 0U;
            dump_block_csv(&blk);
        }
        else if (s_stream_mode == 2U ||
                 (s_stream_mode == 1U && (now_ms - s_last_print_ms) >= 950U))
        {
            s_last_print_ms = now_ms;
            print_result_line(&res, &st);
        }
    }
    else
    {
        BSP_ADC_GetStats(&st);
        if (st.running != 0U && (now_ms - s_last_blk_ms) > BSP_ADC_NO_DATA_MS)
        {
            s_fault_latched = 1U;
            if ((now_ms - s_last_print_ms) >= 1000U)
            {
                s_last_print_ms = now_ms;
                dbg_printf("[WARN] NO_DATA > %u ms (half=%lu full=%lu err=%lu)\r\n",
                           BSP_ADC_NO_DATA_MS,
                           (unsigned long)st.half_cplt_cnt,
                           (unsigned long)st.full_cplt_cnt,
                           (unsigned long)st.adc_err_cnt);
            }
        }
    }

    /* Heartbeat LED (PC13): 500 ms normal, 100 ms fault */
    uint32_t led_period = (s_fault_latched != 0U) ? 100U : 500U;
    if ((now_ms - s_last_led_ms) >= led_period)
    {
        s_last_led_ms = now_ms;
        HAL_GPIO_TogglePin(LED_STATUS_GPIO_Port, LED_STATUS_Pin);
    }
}

/* UART RX callback for debug console on USART2 ------------------------------*/
void HAL_UART_RxCpltCallback(UART_HandleTypeDef *huart)
{
    if (huart->Instance == USART2)
    {
        uint8_t next = (uint8_t)((s_rx_head + 1U) % DBG_RX_QUEUE_SIZE);
        if (next != s_rx_tail)
        {
            s_rx_q[s_rx_head] = s_rx_byte;
            s_rx_head = next;
        }
        (void)HAL_UART_Receive_IT(&huart2, &s_rx_byte, 1U);
    }
}
