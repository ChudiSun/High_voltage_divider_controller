/**
  ******************************************************************************
  * @file    range_control.h
  * @brief   Relay range-switching FSM (INIT->READY->SWITCHING->SETTLING->MEASURING->FAULT)
  *          with dry_run simulation, PB0/PB1 (+PB15 aux) control, and ADC epoch sync.
  ******************************************************************************
  */

#ifndef __RANGE_CONTROL_H__
#define __RANGE_CONTROL_H__

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>

#define RANGE_DEFAULT_STEP_DELAY_MS  15U   /* Inter-relay stagger >= SRD operate/release time */
#define RANGE_DEFAULT_SETTLE_MS      60U   /* LV bench settle time (increase to 350-500ms for RC tau=94ms) */
#define RANGE_DEFAULT_COOLDOWN_MS    300U  /* Anti-chatter minimum dwell between switches */

typedef enum {
    RANGE_STATE_INIT      = 0, /* Inhibited: physical relays OFF, awaiting LV test enable */
    RANGE_STATE_READY     = 1, /* Ready to accept validated range requests */
    RANGE_STATE_SWITCHING = 2, /* Executing non-blocking multi-step coil sequence */
    RANGE_STATE_SETTLING  = 3, /* Blanking contact bounce & RC settling; ADC flagged invalid */
    RANGE_STATE_MEASURING = 4, /* Active stable measurement locked to range_epoch */
    RANGE_STATE_FAULT     = 5  /* Latched fault: coils forced OFF (20 kV NC fail-safe) */
} range_state_t;

typedef enum {
    RANGE_ID_LV_DIRECT = 0, /* Coils OFF, K=1.0 for direct low-voltage PA0 testing */
    RANGE_ID_5KV       = 1, /* 5 kV range */
    RANGE_ID_10KV      = 2, /* 10 kV range */
    RANGE_ID_20KV      = 3  /* 20 kV range (NC fail-safe default when all coils OFF) */
} range_id_t;

typedef enum {
    RANGE_TOPO_2CH_CASCADE   = 0, /* Default: K1(PB0) + K2(PB1) 2xSPDT cascade (K3 spare=0) */
    RANGE_TOPO_3CH_MBB_SHUNT = 1  /* Optional: 3-relay MBB parallel shunt (PB0, PB1, PB15) */
} range_topo_t;

typedef enum {
    RANGE_FAULT_NONE        = 0,
    RANGE_FAULT_INVALID_REQ = 1,
    RANGE_FAULT_NOT_ALLOWED = 2,
    RANGE_FAULT_BAD_STATE   = 3,
    RANGE_FAULT_COOLDOWN    = 4,
    RANGE_FAULT_HARDWARE    = 5,
    RANGE_FAULT_MANUAL_TEST = 6
} range_fault_t;

typedef struct {
    range_state_t state;
    range_id_t    active_range;
    range_id_t    target_range;
    range_topo_t  topology;
    range_fault_t last_fault;
    uint32_t      range_epoch;
    uint8_t       dry_run;          /* 1=virtual simulation only, 0=drive physical GPIOs */
    uint8_t       lv_test_allowed;  /* 1=low-voltage test mode unlocked */
    uint8_t       table_verified;   /* 1=hardware truth table signed off */
    uint8_t       post_settle_drop; /* 1=discard first in-flight DMA block after settling */
    uint8_t       k1_on;            /* PB0 state (COM-H: 1=3.3V ON, 0=0V OFF) */
    uint8_t       k2_on;            /* PB1 state */
    uint8_t       k3_on;            /* PB15 state (3rd relay / aux) */
    uint16_t      step_delay_ms;
    uint16_t      settle_time_ms;
    uint16_t      cooldown_ms;
    uint32_t      switch_cnt;
    uint32_t      rejected_cnt;
    uint32_t      coil_ops[3];      /* OFF->ON actuation count for K1, K2, K3 */
    uint32_t      state_enter_ms;
    uint32_t      last_switch_ms;
} range_status_t;

void RangeControl_Init(void);
void RangeControl_Task(void);

/* Enable/disable low-voltage test mode & physical GPIO actuation */
void RangeControl_SetConfig(uint8_t lv_test_allowed,
                            uint8_t table_verified,
                            uint8_t dry_run,
                            range_topo_t topology);

/* Request range switch; returns 1 if accepted into SWITCHING, 0 if rejected */
uint8_t RangeControl_RequestRange(range_id_t req_range);

void RangeControl_TriggerFault(range_fault_t fault);
void RangeControl_ClearFault(void);

/* Epoch & block validity helpers for bsp_adc / measurement */
uint32_t RangeControl_GetEpoch(void);
uint8_t  RangeControl_ConsumePostSettleDrop(void);
uint8_t  RangeControl_IsMeasurementWindowValid(void);

void RangeControl_GetStatus(range_status_t *out_status);
const char *RangeControl_StateName(range_state_t st);
const char *RangeControl_RangeName(range_id_t r);

#ifdef __cplusplus
}
#endif

#endif /* __RANGE_CONTROL_H__ */
