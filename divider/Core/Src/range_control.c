/**
  ******************************************************************************
  * @file    range_control.c
  * @brief   Relay range-switching FSM with 3-relay MBB, dry_run, and epoch sync.
  ******************************************************************************
  */

#include "range_control.h"
#include "bsp_adc.h"
#include "main.h"
#include <string.h>

typedef struct {
    uint8_t k1;
    uint8_t k2;
    uint8_t k3;
} coil_pattern_t;

static range_status_t s_rc;
static uint8_t        s_switch_step = 0U;

/*
 * Default 3-relay fail-safe MBB truth table (1 relay per branch):
 *   K1(PB0)  wired on NC -> L20 (0 = 20 kV CONNECTED, 1 = 20 kV disconnected)
 *   K2(PB1)  wired on NO -> L10 (1 = 10 kV CONNECTED, 0 = 10 kV disconnected)
 *   K3(PB15) wired on NO -> L5  (1 =  5 kV CONNECTED, 0 =  5 kV disconnected)
 * Power-off / reset / fault (0,0,0) guarantees L20 (20 kV) remains connected.
 */
static const coil_pattern_t s_3ch_failsafe_table[4] = {
    { 0U, 0U, 0U }, /* RANGE_ID_LV_DIRECT: K1=0(NC=20kV), K2=0, K3=0 */
    { 1U, 0U, 1U }, /* RANGE_ID_5KV:       K1=1(off), K2=0(off), K3=1(on) */
    { 1U, 1U, 0U }, /* RANGE_ID_10KV:      K1=1(off), K2=1(on),  K3=0(off) */
    { 0U, 0U, 0U }  /* RANGE_ID_20KV:      K1=0(on),  K2=0(off), K3=0(off) */
};

/*
 * Optional 3-relay all-NO one-hot MBB table (LV bench testing only, 1 LED per range):
 *   K1(PB0).NO=20kV, K2(PB1).NO=10kV, K3(PB15).NO=5kV
 *   Warning: all coils OFF (0,0,0) leaves all 3 branches open; do NOT use with HV.
 */
static const coil_pattern_t s_3ch_onehot_no_table[4] = {
    { 0U, 0U, 0U }, /* RANGE_ID_LV_DIRECT: all OFF */
    { 0U, 0U, 1U }, /* RANGE_ID_5KV:       K3=1 */
    { 0U, 1U, 0U }, /* RANGE_ID_10KV:      K2=1 */
    { 1U, 0U, 0U }  /* RANGE_ID_20KV:      K1=1 */
};

/* Legacy 2xSPDT cascade truth table (PB0=K1, PB1=K2, K3=0) */
static const coil_pattern_t s_2ch_cascade_table[4] = {
    { 0U, 0U, 0U }, /* RANGE_ID_LV_DIRECT: coils OFF */
    { 1U, 1U, 0U }, /* RANGE_ID_5KV:       K1=1, K2=1 */
    { 1U, 0U, 0U }, /* RANGE_ID_10KV:      K1=1, K2=0 */
    { 0U, 0U, 0U }  /* RANGE_ID_20KV:      K1=0, K2=0 (NC default) */
};

static coil_pattern_t get_target_pattern(range_topo_t topo, range_id_t r)
{
    uint8_t idx = ((uint8_t)r <= (uint8_t)RANGE_ID_20KV) ? (uint8_t)r : (uint8_t)RANGE_ID_20KV;
    if (topo == RANGE_TOPO_3CH_ONEHOT_NO)
    {
        return s_3ch_onehot_no_table[idx];
    }
    if (topo == RANGE_TOPO_2CH_CASCADE)
    {
        return s_2ch_cascade_table[idx];
    }
    return s_3ch_failsafe_table[idx];
}

static void write_physical_coils(uint8_t k1, uint8_t k2, uint8_t k3)
{
    HAL_GPIO_WritePin(RELAY_K1_GPIO_Port, RELAY_K1_Pin,
                      (k1 != 0U) ? RELAY_ACTIVE_PIN_STATE : RELAY_INACTIVE_PIN_STATE);
    HAL_GPIO_WritePin(RELAY_K2_GPIO_Port, RELAY_K2_Pin,
                      (k2 != 0U) ? RELAY_ACTIVE_PIN_STATE : RELAY_INACTIVE_PIN_STATE);
    HAL_GPIO_WritePin(RELAY_K3_GPIO_Port, RELAY_K3_Pin,
                      (k3 != 0U) ? RELAY_ACTIVE_PIN_STATE : RELAY_INACTIVE_PIN_STATE);
}

static void apply_coil_pattern(coil_pattern_t pat)
{
    if (s_rc.k1_on == 0U && pat.k1 != 0U)
    {
        s_rc.coil_ops[0]++;
    }
    if (s_rc.k2_on == 0U && pat.k2 != 0U)
    {
        s_rc.coil_ops[1]++;
    }
    if (s_rc.k3_on == 0U && pat.k3 != 0U)
    {
        s_rc.coil_ops[2]++;
    }

    s_rc.k1_on = pat.k1;
    s_rc.k2_on = pat.k2;
    s_rc.k3_on = pat.k3;

    if (s_rc.dry_run == 0U && s_rc.lv_test_allowed != 0U && s_rc.table_verified != 0U)
    {
        write_physical_coils(pat.k1, pat.k2, pat.k3);
    }
    else
    {
        /* Safety interlock: keep physical GPIOs inactive in dry-run or unverified state */
        write_physical_coils(0U, 0U, 0U);
    }
}

static uint8_t patterns_equal(coil_pattern_t a, coil_pattern_t b)
{
    return (a.k1 == b.k1 && a.k2 == b.k2 && a.k3 == b.k3) ? 1U : 0U;
}

static coil_pattern_t compute_intermediate_pattern(coil_pattern_t cur, coil_pattern_t tgt)
{
    coil_pattern_t mid = tgt;

    if (s_rc.topology == RANGE_TOPO_3CH_FAILSAFE_MBB)
    {
        /*
         * Make-Before-Break overlap: keep K1=0 (NC 20kV) if either state uses it,
         * and keep K2=1 / K3=1 (NO 10kV / 5kV) while engaging incoming branch first.
         */
        mid.k1 = (uint8_t)(cur.k1 & tgt.k1);
        mid.k2 = (uint8_t)(cur.k2 | tgt.k2);
        mid.k3 = (uint8_t)(cur.k3 | tgt.k3);
    }
    else if (s_rc.topology == RANGE_TOPO_3CH_ONEHOT_NO)
    {
        /* MBB overlap for 3 all-NO relays: energize incoming before releasing outgoing */
        mid.k1 = (uint8_t)(cur.k1 | tgt.k1);
        mid.k2 = (uint8_t)(cur.k2 | tgt.k2);
        mid.k3 = (uint8_t)(cur.k3 | tgt.k3);
    }
    else
    {
        /* 2xSPDT cascade: drop K1 first when falling back to 20kV, pre-set K2 when going to 5kV */
        if (cur.k1 != 0U && tgt.k1 == 0U && cur.k2 != tgt.k2)
        {
            mid.k1 = 0U;
            mid.k2 = cur.k2;
            mid.k3 = 0U;
        }
        else if (cur.k1 == 0U && tgt.k1 != 0U && cur.k2 == 0U && tgt.k2 != 0U)
        {
            mid.k1 = 0U;
            mid.k2 = 1U;
            mid.k3 = 0U;
        }
    }

    return mid;
}

void RangeControl_Init(void)
{
    memset(&s_rc, 0, sizeof(s_rc));
    write_physical_coils(0U, 0U, 0U);

    s_rc.state            = RANGE_STATE_INIT;
    s_rc.active_range     = RANGE_ID_LV_DIRECT;
    s_rc.target_range     = RANGE_ID_LV_DIRECT;
    s_rc.topology         = RANGE_TOPO_3CH_FAILSAFE_MBB;
    s_rc.last_fault       = RANGE_FAULT_NONE;
    s_rc.range_epoch      = 1U;
    s_rc.dry_run          = 1U; /* Safe default: virtual simulation until hardware verified */
    s_rc.lv_test_allowed  = 0U;
    s_rc.table_verified   = 0U;
    s_rc.post_settle_drop = 0U;
    s_rc.step_delay_ms    = RANGE_DEFAULT_STEP_DELAY_MS;
    s_rc.settle_time_ms   = RANGE_DEFAULT_SETTLE_MS;
    s_rc.cooldown_ms      = RANGE_DEFAULT_COOLDOWN_MS;
    s_rc.state_enter_ms   = HAL_GetTick();
    s_rc.last_switch_ms   = s_rc.state_enter_ms;
    s_switch_step         = 0U;

    /* Allow LV_DIRECT ADC measurements immediately on boot while relays stay inhibited */
    BSP_ADC_SetRangeContext(s_rc.range_epoch, (uint8_t)s_rc.active_range, 0U);
}

void RangeControl_SetConfig(uint8_t lv_test_allowed,
                            uint8_t table_verified,
                            uint8_t dry_run,
                            range_topo_t topology)
{
    s_rc.topology       = ((uint8_t)topology <= (uint8_t)RANGE_TOPO_2CH_CASCADE) ?
                          topology : RANGE_TOPO_3CH_FAILSAFE_MBB;
    s_rc.table_verified = (table_verified != 0U) ? 1U : 0U;

    if (lv_test_allowed == 0U)
    {
        s_rc.lv_test_allowed  = 0U;
        s_rc.dry_run          = 1U;
        s_rc.state            = RANGE_STATE_INIT;
        s_rc.active_range     = RANGE_ID_LV_DIRECT;
        s_rc.target_range     = RANGE_ID_LV_DIRECT;
        s_rc.post_settle_drop = 0U;
        s_rc.range_epoch++;
        apply_coil_pattern(get_target_pattern(s_rc.topology, RANGE_ID_LV_DIRECT));
        BSP_ADC_SetRangeContext(s_rc.range_epoch, (uint8_t)RANGE_ID_LV_DIRECT, 0U);
        return;
    }

    s_rc.lv_test_allowed = 1U;
    /* Refuse disabling dry_run unless truth table is explicitly marked verified */
    if (dry_run == 0U && s_rc.table_verified != 0U)
    {
        s_rc.dry_run = 0U;
    }
    else
    {
        s_rc.dry_run = 1U;
    }

    if (s_rc.state == RANGE_STATE_INIT)
    {
        s_rc.state          = RANGE_STATE_READY;
        s_rc.state_enter_ms = HAL_GetTick();
    }

    if (s_rc.state == RANGE_STATE_READY || s_rc.state == RANGE_STATE_MEASURING)
    {
        apply_coil_pattern(get_target_pattern(s_rc.topology, s_rc.active_range));
    }
}

uint8_t RangeControl_RequestRange(range_id_t req_range)
{
    uint32_t now_ms = HAL_GetTick();

    if ((uint8_t)req_range > (uint8_t)RANGE_ID_20KV)
    {
        s_rc.last_fault = RANGE_FAULT_INVALID_REQ;
        s_rc.rejected_cnt++;
        return 0U;
    }

    if (s_rc.lv_test_allowed == 0U || s_rc.state == RANGE_STATE_INIT)
    {
        s_rc.last_fault = RANGE_FAULT_NOT_ALLOWED;
        s_rc.rejected_cnt++;
        return 0U;
    }

    if (s_rc.state != RANGE_STATE_READY && s_rc.state != RANGE_STATE_MEASURING)
    {
        s_rc.last_fault = RANGE_FAULT_BAD_STATE;
        s_rc.rejected_cnt++;
        return 0U;
    }

    if (req_range == s_rc.active_range)
    {
        /* Ignore duplicate request to same range */
        s_rc.rejected_cnt++;
        return 0U;
    }

    if (s_rc.switch_cnt > 0U && (now_ms - s_rc.last_switch_ms) < s_rc.cooldown_ms)
    {
        s_rc.last_fault = RANGE_FAULT_COOLDOWN;
        s_rc.rejected_cnt++;
        return 0U;
    }

    s_rc.target_range     = req_range;
    s_rc.range_epoch++;
    s_rc.state            = RANGE_STATE_SWITCHING;
    s_rc.state_enter_ms   = now_ms;
    s_rc.post_settle_drop = 0U;
    s_switch_step         = 0U;

    /* Immediately mark ADC stream as settling so no pre/mid-switch block appears valid */
    BSP_ADC_SetRangeContext(s_rc.range_epoch, (uint8_t)req_range, 1U);
    return 1U;
}

void RangeControl_Task(void)
{
    uint32_t now_ms = HAL_GetTick();
    coil_pattern_t cur = { s_rc.k1_on, s_rc.k2_on, s_rc.k3_on };
    coil_pattern_t tgt = get_target_pattern(s_rc.topology, s_rc.target_range);

    if (s_rc.state == RANGE_STATE_SWITCHING)
    {
        if (s_switch_step == 0U)
        {
            coil_pattern_t mid = compute_intermediate_pattern(cur, tgt);
            if (patterns_equal(mid, tgt) == 0U && patterns_equal(mid, cur) == 0U)
            {
                apply_coil_pattern(mid);
                s_switch_step       = 1U;
                s_rc.state_enter_ms = now_ms;
            }
            else
            {
                apply_coil_pattern(tgt);
                s_rc.state          = RANGE_STATE_SETTLING;
                s_rc.state_enter_ms = now_ms;
            }
        }
        else
        {
            if ((now_ms - s_rc.state_enter_ms) >= s_rc.step_delay_ms)
            {
                apply_coil_pattern(tgt);
                s_rc.state          = RANGE_STATE_SETTLING;
                s_rc.state_enter_ms = now_ms;
            }
        }
    }
    else if (s_rc.state == RANGE_STATE_SETTLING)
    {
        if ((now_ms - s_rc.state_enter_ms) >= s_rc.settle_time_ms)
        {
            s_rc.active_range     = s_rc.target_range;
            s_rc.last_switch_ms   = now_ms;
            s_rc.switch_cnt++;
            /* Discard any in-flight half-buffer spanning the settling boundary */
            s_rc.post_settle_drop = 1U;
            BSP_ADC_FlushPending();
            BSP_ADC_SetRangeContext(s_rc.range_epoch, (uint8_t)s_rc.active_range, 0U);
            s_rc.state            = RANGE_STATE_MEASURING;
            s_rc.state_enter_ms   = now_ms;
        }
    }
}

void RangeControl_TriggerFault(range_fault_t fault)
{
    /* Force immediate fail-safe release to NC (20 kV) */
    write_physical_coils(0U, 0U, 0U);
    s_rc.k1_on            = 0U;
    s_rc.k2_on            = 0U;
    s_rc.k3_on            = 0U;
    s_rc.state            = RANGE_STATE_FAULT;
    s_rc.active_range     = RANGE_ID_20KV;
    s_rc.target_range     = RANGE_ID_20KV;
    s_rc.last_fault       = fault;
    s_rc.post_settle_drop = 0U;
    s_rc.range_epoch++;
    s_rc.state_enter_ms   = HAL_GetTick();
    BSP_ADC_SetRangeContext(s_rc.range_epoch, (uint8_t)RANGE_ID_20KV, 1U);
}

void RangeControl_ClearFault(void)
{
    if (s_rc.state != RANGE_STATE_FAULT)
    {
        return;
    }
    write_physical_coils(0U, 0U, 0U);
    s_rc.k1_on            = 0U;
    s_rc.k2_on            = 0U;
    s_rc.k3_on            = 0U;
    s_rc.last_fault       = RANGE_FAULT_NONE;
    s_rc.active_range     = RANGE_ID_LV_DIRECT;
    s_rc.target_range     = RANGE_ID_LV_DIRECT;
    s_rc.post_settle_drop = 0U;
    s_rc.range_epoch++;
    s_rc.state            = (s_rc.lv_test_allowed != 0U) ? RANGE_STATE_READY : RANGE_STATE_INIT;
    s_rc.state_enter_ms   = HAL_GetTick();
    BSP_ADC_SetRangeContext(s_rc.range_epoch, (uint8_t)s_rc.active_range, 0U);
}

uint32_t RangeControl_GetEpoch(void)
{
    return s_rc.range_epoch;
}

uint8_t RangeControl_ConsumePostSettleDrop(void)
{
    if (s_rc.post_settle_drop != 0U)
    {
        s_rc.post_settle_drop = 0U;
        return 1U;
    }
    return 0U;
}

uint8_t RangeControl_IsMeasurementWindowValid(void)
{
    return (s_rc.state == RANGE_STATE_INIT ||
            s_rc.state == RANGE_STATE_READY ||
            s_rc.state == RANGE_STATE_MEASURING) ? 1U : 0U;
}

void RangeControl_GetStatus(range_status_t *out_status)
{
    if (out_status != NULL)
    {
        *out_status = s_rc;
    }
}

const char *RangeControl_StateName(range_state_t st)
{
    switch (st)
    {
    case RANGE_STATE_INIT:      return "INIT";
    case RANGE_STATE_READY:     return "READY";
    case RANGE_STATE_SWITCHING: return "SWITCHING";
    case RANGE_STATE_SETTLING:  return "SETTLING";
    case RANGE_STATE_MEASURING: return "MEASURING";
    case RANGE_STATE_FAULT:     return "FAULT";
    default:                    return "UNK";
    }
}

const char *RangeControl_RangeName(range_id_t r)
{
    switch (r)
    {
    case RANGE_ID_LV_DIRECT: return "LV";
    case RANGE_ID_5KV:       return "5kV";
    case RANGE_ID_10KV:      return "10kV";
    case RANGE_ID_20KV:      return "20kV";
    default:                 return "?";
    }
}
