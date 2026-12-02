/**
  ******************************************************************************
  * @file    measurement.h
  * @brief   AC RMS calculation, clipping/bias diagnostics, and SIM injection.
  ******************************************************************************
  */

#ifndef __MEASUREMENT_H__
#define __MEASUREMENT_H__

#ifdef __cplusplus
extern "C" {
#endif

#include "bsp_adc.h"
#include <stdint.h>

#define MEAS_NUM_RANGES        4U   /* 0=LV direct, 1=5kV, 2=10kV, 3=20kV */
#define MEAS_CLIP_LOW_CODE     10U
#define MEAS_CLIP_HIGH_CODE    4085U
#define MEAS_CLIP_MIN_SAMPLES  2U
#define MEAS_MIN_AC_PP_CODES   30U  /* ~24 mVpp threshold to report valid AC frequency */

/* Fault bitmask */
#define FAULT_NONE             0x0000U
#define FAULT_DMA_OVERRUN      0x0001U
#define FAULT_CLIPPING         0x0002U
#define FAULT_BIAS_DRIFT       0x0004U
#define FAULT_EPOCH_MISMATCH   0x0008U
#define FAULT_NO_DATA          0x0010U
#define FAULT_BAD_INPUT        0x0020U

typedef struct {
    float   vref_v;                   /* Measured or nominal VDDA (V) */
    float   frontend_gain_a;          /* Linear conditioning gain |a| (1.0 in LV test) */
    float   k_range[MEAS_NUM_RANGES]; /* Divider ratio per range (1.0 in LV test) */
    float   expected_bias_v;          /* Expected DC bias for AC conditioning (e.g. 1.65 V) */
    float   bias_tol_v;               /* Allowed DC bias deviation (e.g. 0.35 V) */
    uint8_t check_bias_drift;         /* 0=disabled (DC pot test), 1=enabled (AC test) */
    uint8_t calibrated;               /* 0=LV test/uncalibrated, 1=calibrated HV ready */
} calib_cfg_t;

typedef struct {
    uint32_t         block_seq;
    uint32_t         range_epoch;
    uint8_t          cmd_range;
    bsp_adc_source_t source;
    uint16_t         min_code;
    uint16_t         max_code;
    uint16_t         clip_cnt;
    float            mean_code;
    float            mean_adc_v;
    float            rms_adc_ac_v;
    float            rms_hv_v;
    float            freq_hz;
    uint16_t         fault_flags;
    uint8_t          valid;
} meas_result_t;

void Measurement_InitDefaultCalib(calib_cfg_t *cal);

void Measurement_ProcessBlock(const bsp_adc_block_t *blk,
                              const calib_cfg_t     *cal,
                              uint32_t               expected_epoch,
                              meas_result_t         *out);

/* Software-injected deterministic waveforms (SIM mode) for M3a self-test */
void Measurement_GenerateSimSine(uint16_t *dst,
                                 uint16_t  len,
                                 float     vref_v,
                                 float     bias_v,
                                 float     vpp_v,
                                 float     freq_hz,
                                 float     fs_hz);

void Measurement_GenerateSimClipped(uint16_t *dst, uint16_t len);

#ifdef __cplusplus
}
#endif

#endif /* __MEASUREMENT_H__ */
