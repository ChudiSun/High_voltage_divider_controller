/**
  ******************************************************************************
  * @file    adc_debug.c
  * @brief   Lightweight USART2 debug console + Keil Watch live-debug variables.
  ******************************************************************************
  */

#include "adc_debug.h"
#include "bsp_adc.h"
#include "usart.h"
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#define DBG_RX_QUEUE_SIZE 16U
#define DBG_LOG_BUF_SIZE  224U
#define DBG_RC_REQ_IDLE   0xFFU

/* Global symbols exported for Keil Watch 1 (Periodic Window Update) */
volatile meas_result_t   g_dbg_last_meas;
volatile meas_result_t   g_dbg_sim_sine;
volatile meas_result_t   g_dbg_sim_clipped;
volatile bsp_adc_stats_t g_dbg_adc_stats;
volatile calib_cfg_t     g_dbg_cal;
volatile range_status_t  g_dbg_range_status;
volatile uint16_t        g_dbg_cycle_preview[DBG_CYCLE_PREVIEW_LEN];
volatile uint32_t        g_dbg_live_tick_ms    = 0U;
volatile uint8_t         g_dbg_cmd_sim         = 0U;
volatile uint8_t         g_dbg_cmd_vrefint     = 0U;
volatile uint8_t         g_dbg_cmd_pause       = 0U;
volatile uint8_t         g_dbg_cmd_reset_stats = 0U;

volatile uint8_t         g_dbg_rc_allow_lv     = 0U;
volatile uint8_t         g_dbg_rc_table_ok     = 0U;
volatile uint8_t         g_dbg_rc_dry_run      = 1U;
volatile uint8_t         g_dbg_rc_topology     = 1U;
volatile uint8_t         g_dbg_rc_req_range    = DBG_RC_REQ_IDLE;
volatile uint8_t         g_dbg_rc_clear_fault  = 0U;
volatile uint8_t         g_dbg_rc_fault_test   = 0U;

static uint16_t s_sim_buf[BSP_ADC_BLOCK_LEN];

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

static uint8_t s_prev_allow_lv  = 0U;
static uint8_t s_prev_table_ok  = 0U;
static uint8_t s_prev_dry_run   = 1U;
static uint8_t s_prev_topology  = 1U;

static void copy_calib_snapshot(calib_cfg_t *dst)
{
    memcpy(dst, (const void *)&g_dbg_cal, sizeof(*dst));
}

static void fmt_u_fixed(char *dst, size_t dst_sz, float val, uint8_t decimals)
{
    uint32_t scale = 1U;
    uint32_t scaled;
    uint32_t ipart;
    uint32_t fpart;

    if (val < 0.0f)
    {
        val = 0.0f;
    }
    for (uint8_t i = 0U; i < decimals; i++)
    {
        scale *= 10U;
    }
    scaled = (uint32_t)(val * (float)scale + 0.5f);
    ipart  = scaled / scale;
    fpart  = scaled % scale;

    if (decimals == 2U)
    {
        (void)snprintf(dst, dst_sz, "%lu.%02lu", (unsigned long)ipart, (unsigned long)fpart);
    }
    else if (decimals == 3U)
    {
        (void)snprintf(dst, dst_sz, "%lu.%03lu", (unsigned long)ipart, (unsigned long)fpart);
    }
    else
    {
        (void)snprintf(dst, dst_sz, "%lu.%04lu", (unsigned long)ipart, (unsigned long)fpart);
    }
}

static void sync_range_watch_vars(void)
{
    range_status_t rs;
    RangeControl_GetStatus(&rs);
    memcpy((void *)&g_dbg_range_status, &rs, sizeof(rs));

    g_dbg_rc_allow_lv = rs.lv_test_allowed;
    g_dbg_rc_table_ok = rs.table_verified;
    g_dbg_rc_dry_run  = rs.dry_run;
    g_dbg_rc_topology = (uint8_t)rs.topology;

    s_prev_allow_lv = g_dbg_rc_allow_lv;
    s_prev_table_ok = g_dbg_rc_table_ok;
    s_prev_dry_run  = g_dbg_rc_dry_run;
    s_prev_topology = g_dbg_rc_topology;
}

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

static void print_range_banner(void)
{
    range_status_t rs;
    RangeControl_GetStatus(&rs);
    dbg_printf("[RC] st=%s rng=%s->%s ep=%lu topo=%u mode=%s allow=%u tbl=%u K1/2/3=%u/%u/%u flt=%u\r\n",
               RangeControl_StateName(rs.state),
               RangeControl_RangeName(rs.active_range),
               RangeControl_RangeName(rs.target_range),
               (unsigned long)rs.range_epoch,
               (unsigned)rs.topology,
               rs.dry_run ? "DRY" : "REAL",
               rs.lv_test_allowed,
               rs.table_verified,
               rs.k1_on, rs.k2_on, rs.k3_on,
               (unsigned)rs.last_fault);
}

static void print_help(void)
{
    calib_cfg_t cal;
    char s_vref[16], s_gain[16];
    copy_calib_snapshot(&cal);
    fmt_u_fixed(s_vref, sizeof(s_vref), cal.vref_v, 3U);
    fmt_u_fixed(s_gain, sizeof(s_gain), cal.frontend_gain_a, 3U);

    dbg_printf("\r\n=== F103 ADC1+TIM3+DMA + RangeControl Console (USART2 115200 8N1) ===\r\n");
    dbg_printf("ADC Commands:\r\n");
    dbg_printf("  h/? : Help   m : Log rate   d : Dump CSV   s : SIM test\r\n");
    dbg_printf("  b   : Bias check (%s)   v : VREFINT   p : Pause/Resume   r : Reset stats\r\n",
               cal.check_bias_drift ? "ON" : "OFF");
    dbg_printf("Range Commands:\r\n");
    dbg_printf("  t   : Toggle LV test allow (+table_ok in dry_run)  y : Toggle DRY/REAL GPIO\r\n");
    dbg_printf("  0/1/2/3 : Req LV / 5kV / 10kV / 20kV   x : Trigger FAULT   c : Clear FAULT\r\n");
    dbg_printf("Config: Vref=%sV a=%s Fs=%uHz N=%u\r\n",
               s_vref, s_gain, BSP_ADC_SAMPLE_RATE_HZ, BSP_ADC_BLOCK_LEN);
    print_range_banner();
}

static void print_result_line(const meas_result_t *res,
                              const bsp_adc_stats_t *st,
                              const range_status_t *rs)
{
    char s_vdc[16], s_vac[16], s_freq[16], s_vout[16];
    fmt_u_fixed(s_vdc,  sizeof(s_vdc),  res->mean_adc_v,   4U);
    fmt_u_fixed(s_vac,  sizeof(s_vac),  res->rms_adc_ac_v, 4U);
    fmt_u_fixed(s_freq, sizeof(s_freq), res->freq_hz,      2U);
    fmt_u_fixed(s_vout, sizeof(s_vout), res->rms_hv_v,     4U);

    dbg_printf("[MEAS] seq=%lu %s st=%s/%s ep=%lu min=%u max=%u Vdc=%sV Vac=%sV f=%sHz Vout=%sV ovr=%lu flt=0x%04X ok=%u\r\n",
               (unsigned long)res->block_seq,
               (res->source == BSP_ADC_SRC_SIM) ? "SIM" : "ADC",
               RangeControl_StateName(rs->state),
               RangeControl_RangeName(rs->active_range),
               (unsigned long)res->range_epoch,
               res->min_code,
               res->max_code,
               s_vdc,
               s_vac,
               s_freq,
               s_vout,
               (unsigned long)st->overrun_cnt,
               res->fault_flags,
               res->valid);
}

static void dump_block_csv(const bsp_adc_block_t *blk)
{
    calib_cfg_t cal;
    char s_vref[16];
    copy_calib_snapshot(&cal);
    fmt_u_fixed(s_vref, sizeof(s_vref), cal.vref_v, 3U);

    dbg_printf("# CSV_START seq=%lu fs=%uHz n=%u vref=%sV ep=%lu rng=%u\r\n",
               (unsigned long)blk->block_seq,
               BSP_ADC_SAMPLE_RATE_HZ,
               blk->len,
               s_vref,
               (unsigned long)blk->range_epoch,
               blk->cmd_range);
    dbg_printf("idx,code,mv\r\n");

    for (uint16_t i = 0U; i < blk->len; i++)
    {
        uint32_t mv_x10 = ((uint32_t)blk->samples[i] * (uint32_t)(cal.vref_v * 1000.0f) * 10U + 2047U) / 4095U;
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

static void run_sim_self_test(uint8_t print_uart)
{
    bsp_adc_block_t sim_blk;
    meas_result_t res;
    bsp_adc_stats_t st;
    range_status_t rs;
    calib_cfg_t cal;

    copy_calib_snapshot(&cal);
    BSP_ADC_GetStats(&st);
    RangeControl_GetStatus(&rs);

    /* Case 1: 50 Hz, 2.0 Vpp, +1.65 V bias -> expected Vac_rms ~ 0.7071 V */
    Measurement_GenerateSimSine(s_sim_buf, BSP_ADC_BLOCK_LEN,
                                cal.vref_v, 1.650f, 2.000f,
                                50.0f, (float)BSP_ADC_SAMPLE_RATE_HZ);
    memset(&sim_blk, 0, sizeof(sim_blk));
    sim_blk.samples   = s_sim_buf;
    sim_blk.len       = BSP_ADC_BLOCK_LEN;
    sim_blk.block_seq = 1U;
    sim_blk.source    = BSP_ADC_SRC_SIM;

    Measurement_ProcessBlock(&sim_blk, &cal, 0U, &res);
    memcpy((void *)&g_dbg_sim_sine, &res, sizeof(res));
    if (print_uart != 0U)
    {
        dbg_printf("[SIM1 50Hz 2Vpp] exp_Vac=0.7071V -> ");
        print_result_line(&res, &st, &rs);
    }

    /* Case 2: Clipped waveform -> expected fault=FAULT_CLIPPING(0x0002), valid=0 */
    Measurement_GenerateSimClipped(s_sim_buf, BSP_ADC_BLOCK_LEN);
    sim_blk.block_seq = 2U;
    Measurement_ProcessBlock(&sim_blk, &cal, 0U, &res);
    memcpy((void *)&g_dbg_sim_clipped, &res, sizeof(res));
    if (print_uart != 0U)
    {
        dbg_printf("[SIM2 Clipped]   exp_flt=0x0002 -> ");
        print_result_line(&res, &st, &rs);
    }
}

static uint8_t decode_watch_range_code(uint8_t code, range_id_t *out_range)
{
    switch (code)
    {
    case 0U: *out_range = RANGE_ID_LV_DIRECT; return 1U;
    case 1U:
    case 5U: *out_range = RANGE_ID_5KV;       return 1U;
    case 2U:
    case 10U: *out_range = RANGE_ID_10KV;     return 1U;
    case 3U:
    case 20U: *out_range = RANGE_ID_20KV;     return 1U;
    default: return 0U;
    }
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
    range_status_t rs;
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
        run_sim_self_test(1U);
        break;

    case 'b':
    case 'B':
        g_dbg_cal.check_bias_drift = (g_dbg_cal.check_bias_drift == 0U) ? 1U : 0U;
        dbg_printf("[CMD] bias_drift_check=%s\r\n", g_dbg_cal.check_bias_drift ? "ON" : "OFF");
        break;

    case 'v':
    case 'V':
        if (BSP_ADC_MeasureVrefintMv(&vdda_mv) == HAL_OK)
        {
            BSP_ADC_GetStats(&st);
            memcpy((void *)&g_dbg_adc_stats, &st, sizeof(st));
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
            g_dbg_cmd_pause = 1U;
            dbg_printf("[CMD] ADC+TIM3 PAUSED\r\n");
        }
        else
        {
            if (BSP_ADC_Start() == HAL_OK)
            {
                g_dbg_cmd_pause = 0U;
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

    case 't':
    case 'T':
        RangeControl_GetStatus(&rs);
        if (rs.lv_test_allowed == 0U)
        {
            RangeControl_SetConfig(1U, 1U, rs.dry_run, rs.topology);
        }
        else
        {
            RangeControl_SetConfig(0U, rs.table_verified, 1U, rs.topology);
        }
        sync_range_watch_vars();
        print_range_banner();
        break;

    case 'y':
    case 'Y':
        RangeControl_GetStatus(&rs);
        if (rs.lv_test_allowed == 0U || rs.table_verified == 0U)
        {
            dbg_printf("[RC] Refused REAL GPIO: enable LV test ('t') and verify table first\r\n");
        }
        else
        {
            RangeControl_SetConfig(rs.lv_test_allowed, rs.table_verified,
                                   (rs.dry_run == 0U) ? 1U : 0U, rs.topology);
            sync_range_watch_vars();
            print_range_banner();
        }
        break;

    case '0':
    case '1':
    case '2':
    case '3':
        if (RangeControl_RequestRange((range_id_t)(cmd - '0')) != 0U)
        {
            dbg_printf("[RC] Accepted switch -> %s\r\n",
                       RangeControl_RangeName((range_id_t)(cmd - '0')));
        }
        else
        {
            RangeControl_GetStatus(&rs);
            dbg_printf("[RC] Rejected switch -> %s (flt=%u st=%s)\r\n",
                       RangeControl_RangeName((range_id_t)(cmd - '0')),
                       (unsigned)rs.last_fault,
                       RangeControl_StateName(rs.state));
        }
        sync_range_watch_vars();
        break;

    case 'x':
    case 'X':
        RangeControl_TriggerFault(RANGE_FAULT_MANUAL_TEST);
        sync_range_watch_vars();
        print_range_banner();
        break;

    case 'c':
    case 'C':
        RangeControl_ClearFault();
        sync_range_watch_vars();
        print_range_banner();
        break;

    case '\r':
    case '\n':
        break;

    default:
        dbg_printf("[CMD] Unknown '%c' (press 'h' for help)\r\n", cmd);
        break;
    }
}

static void process_watch_commands(void)
{
    bsp_adc_stats_t st;
    uint16_t vdda_mv = 0U;
    range_id_t req_r;

    if (g_dbg_cmd_sim != 0U)
    {
        g_dbg_cmd_sim = 0U;
        run_sim_self_test(0U);
    }

    if (g_dbg_cmd_vrefint != 0U)
    {
        g_dbg_cmd_vrefint = 0U;
        (void)BSP_ADC_MeasureVrefintMv(&vdda_mv);
    }

    if (g_dbg_cmd_reset_stats != 0U)
    {
        g_dbg_cmd_reset_stats = 0U;
        BSP_ADC_ResetStats();
        s_fault_latched = 0U;
    }

    BSP_ADC_GetStats(&st);
    if (g_dbg_cmd_pause != 0U && st.running != 0U)
    {
        BSP_ADC_Stop();
    }
    else if (g_dbg_cmd_pause == 0U && st.running == 0U)
    {
        if (BSP_ADC_Start() == HAL_OK)
        {
            s_last_blk_ms = HAL_GetTick();
        }
    }

    /* Range control Watch 1 config changes */
    if (g_dbg_rc_allow_lv != s_prev_allow_lv ||
        g_dbg_rc_table_ok != s_prev_table_ok ||
        g_dbg_rc_dry_run  != s_prev_dry_run  ||
        g_dbg_rc_topology != s_prev_topology)
    {
        range_topo_t topo = (g_dbg_rc_topology <= (uint8_t)RANGE_TOPO_2CH_CASCADE) ?
                            (range_topo_t)g_dbg_rc_topology : RANGE_TOPO_3CH_FAILSAFE_MBB;
        RangeControl_SetConfig(g_dbg_rc_allow_lv, g_dbg_rc_table_ok, g_dbg_rc_dry_run, topo);
        sync_range_watch_vars();
    }

    if (g_dbg_rc_fault_test != 0U)
    {
        g_dbg_rc_fault_test = 0U;
        RangeControl_TriggerFault(RANGE_FAULT_MANUAL_TEST);
    }

    if (g_dbg_rc_clear_fault != 0U)
    {
        g_dbg_rc_clear_fault = 0U;
        RangeControl_ClearFault();
    }

    if (g_dbg_rc_req_range != DBG_RC_REQ_IDLE)
    {
        uint8_t raw_req = g_dbg_rc_req_range;
        g_dbg_rc_req_range = DBG_RC_REQ_IDLE;
        if (decode_watch_range_code(raw_req, &req_r) != 0U)
        {
            (void)RangeControl_RequestRange(req_r);
        }
        else
        {
            /* Reject invalid code without latching FAULT (e.g. hex typo in Watch 1) */
            (void)RangeControl_RequestRange((range_id_t)0xFFU);
        }
    }
}

void ADC_Debug_Init(void)
{
    calib_cfg_t init_cal;
    bsp_adc_stats_t st;
    uint16_t boot_vdda_mv = 0U;

    Measurement_InitDefaultCalib(&init_cal);
    memcpy((void *)&g_dbg_cal, &init_cal, sizeof(init_cal));
    memset((void *)&g_dbg_last_meas, 0, sizeof(g_dbg_last_meas));
    memset((void *)g_dbg_cycle_preview, 0, sizeof(g_dbg_cycle_preview));

    BSP_ADC_Init();
    RangeControl_Init();
    sync_range_watch_vars();

    if (BSP_ADC_MeasureVrefintMv(&boot_vdda_mv) == HAL_OK)
    {
        /* Keep default 3.300V unless user explicitly updates calibration, just log estimate */
        dbg_printf("\r\n[BOOT] VREFINT est VDDA=%u mV\r\n", boot_vdda_mv);
    }

    /* Populate SIM Watch variables once at boot so Watch 1 shows reference results immediately */
    run_sim_self_test(0U);

    if (BSP_ADC_Start() != HAL_OK)
    {
        dbg_printf("[BOOT] ERROR: BSP_ADC_Start failed!\r\n");
    }

    BSP_ADC_GetStats(&st);
    memcpy((void *)&g_dbg_adc_stats, &st, sizeof(st));

    s_last_print_ms    = HAL_GetTick();
    s_last_led_ms      = s_last_print_ms;
    s_last_blk_ms      = s_last_print_ms;
    g_dbg_live_tick_ms = s_last_print_ms;

    print_help();
    (void)HAL_UART_Receive_IT(&huart2, &s_rx_byte, 1U);
}

void ADC_Debug_Task(void)
{
    uint8_t cmd;
    bsp_adc_block_t blk;
    meas_result_t res;
    bsp_adc_stats_t st;
    range_status_t rs;
    calib_cfg_t cal;
    uint32_t now_ms = HAL_GetTick();

    g_dbg_live_tick_ms = now_ms;

    while (pop_rx_cmd(&cmd) != 0U)
    {
        handle_command(cmd);
    }

    process_watch_commands();
    RangeControl_Task();
    RangeControl_GetStatus(&rs);
    memcpy((void *)&g_dbg_range_status, &rs, sizeof(rs));

    if (BSP_ADC_PollBlock(&blk) != 0U)
    {
        s_last_blk_ms = now_ms;
        BSP_ADC_GetStats(&st);
        copy_calib_snapshot(&cal);

        Measurement_ProcessBlock(&blk, &cal, RangeControl_GetEpoch(), &res);

        /* Discard first in-flight block after SETTLING or any non-measuring range state */
        if (RangeControl_ConsumePostSettleDrop() != 0U ||
            RangeControl_IsMeasurementWindowValid() == 0U)
        {
            res.fault_flags |= FAULT_EPOCH_MISMATCH;
            res.rms_hv_v     = 0.0f;
            res.valid        = 0U;
        }

        s_fault_latched = (res.valid == 0U || rs.state == RANGE_STATE_FAULT) ? 1U : 0U;

        memcpy((void *)&g_dbg_last_meas, &res, sizeof(res));
        memcpy((void *)&g_dbg_adc_stats, &st, sizeof(st));
        for (uint16_t i = 0U; i < DBG_CYCLE_PREVIEW_LEN && i < blk.len; i++)
        {
            g_dbg_cycle_preview[i] = blk.samples[i];
        }

        if (s_dump_next_csv != 0U)
        {
            s_dump_next_csv = 0U;
            dump_block_csv(&blk);
        }
        else if (s_stream_mode == 2U ||
                 (s_stream_mode == 1U && (now_ms - s_last_print_ms) >= 950U))
        {
            s_last_print_ms = now_ms;
            print_result_line(&res, &st, &rs);
        }
    }
    else
    {
        BSP_ADC_GetStats(&st);
        memcpy((void *)&g_dbg_adc_stats, &st, sizeof(st));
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

    /* Heartbeat LED (PC13): 500 ms normal, 100 ms fault/settling */
    uint32_t led_period = (s_fault_latched != 0U || rs.state == RANGE_STATE_FAULT) ? 100U : 500U;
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
