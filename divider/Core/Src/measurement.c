/**
  ******************************************************************************
  * @file    measurement.c
  * @brief   AC RMS calculation, clipping/bias diagnostics, and SIM injection.
  ******************************************************************************
  */

#include "measurement.h"
#include <math.h>
#include <string.h>

#define MEAS_TWO_PI_F 6.283185307f

void Measurement_InitDefaultCalib(calib_cfg_t *cal)
{
    if (cal == NULL)
    {
        return;
    }
    cal->vref_v           = 3.300f;
    cal->frontend_gain_a  = 1.000f;
    for (uint8_t i = 0U; i < MEAS_NUM_RANGES; i++)
    {
        cal->k_range[i] = 1.000f;
    }
    cal->expected_bias_v  = 1.650f;
    cal->bias_tol_v       = 0.350f;
    cal->check_bias_drift = 0U;
    cal->calibrated       = 0U;
}

void Measurement_ProcessBlock(const bsp_adc_block_t *blk,
                              const calib_cfg_t     *cal,
                              uint32_t               expected_epoch,
                              meas_result_t         *out)
{
    uint32_t sum_d  = 0U;
    uint64_t sum_d2 = 0ULL; /* Max 400 * 4095^2 = 6.71e9 > UINT32_MAX */
    uint16_t min_d  = 4095U;
    uint16_t max_d  = 0U;
    uint16_t clip_cnt = 0U;
    double n;
    double mean_d;
    double var_d;
    double v_lsb;

    if (out == NULL)
    {
        return;
    }
    memset(out, 0, sizeof(*out));

    if (blk == NULL || cal == NULL || blk->samples == NULL || blk->len == 0U ||
        cal->vref_v <= 0.1f || fabsf(cal->frontend_gain_a) < 1e-6f)
    {
        out->fault_flags = FAULT_BAD_INPUT;
        return;
    }

    out->block_seq   = blk->block_seq;
    out->range_epoch = blk->range_epoch;
    out->cmd_range   = blk->cmd_range;
    out->source      = blk->source;

    /* Single-pass integer accumulation in ADC code domain (no float inside loop) */
    for (uint16_t i = 0U; i < blk->len; i++)
    {
        uint16_t d = blk->samples[i];
        sum_d  += (uint32_t)d;
        sum_d2 += (uint64_t)d * (uint64_t)d;
        if (d < min_d)
        {
            min_d = d;
        }
        if (d > max_d)
        {
            max_d = d;
        }
        if (d <= MEAS_CLIP_LOW_CODE || d >= MEAS_CLIP_HIGH_CODE)
        {
            clip_cnt++;
        }
    }

    n      = (double)blk->len;
    mean_d = (double)sum_d / n;
    var_d  = ((double)sum_d2 / n) - (mean_d * mean_d);
    if (var_d < 0.0)
    {
        /* Clamp tiny negative rounding noise near zero variance */
        var_d = 0.0;
    }

    v_lsb             = (double)cal->vref_v / 4095.0;
    out->min_code     = min_d;
    out->max_code     = max_d;
    out->clip_cnt     = clip_cnt;
    out->mean_code    = (float)mean_d;
    out->mean_adc_v   = (float)(mean_d * v_lsb);
    out->rms_adc_ac_v = (float)(sqrt(var_d) * v_lsb);

    /* Diagnostic checks before publishing valid result */
    if (blk->overrun != 0U)
    {
        out->fault_flags |= FAULT_DMA_OVERRUN;
    }
    if (blk->settling != 0U || blk->range_epoch != expected_epoch)
    {
        out->fault_flags |= FAULT_EPOCH_MISMATCH;
    }
    if (clip_cnt >= MEAS_CLIP_MIN_SAMPLES)
    {
        out->fault_flags |= FAULT_CLIPPING;
    }
    if (cal->check_bias_drift != 0U)
    {
        if (fabsf(out->mean_adc_v - cal->expected_bias_v) > cal->bias_tol_v)
        {
            out->fault_flags |= FAULT_BIAS_DRIFT;
        }
    }

    if (out->fault_flags == FAULT_NONE)
    {
        uint8_t r_idx = (blk->cmd_range < MEAS_NUM_RANGES) ? blk->cmd_range : 0U;
        out->rms_hv_v = (out->rms_adc_ac_v / fabsf(cal->frontend_gain_a)) * cal->k_range[r_idx];
        out->valid    = 1U;
    }
    else
    {
        out->rms_hv_v = 0.0f;
        out->valid    = 0U;
    }
}

void Measurement_GenerateSimSine(uint16_t *dst,
                                 uint16_t  len,
                                 float     vref_v,
                                 float     bias_v,
                                 float     vpp_v,
                                 float     freq_hz,
                                 float     fs_hz)
{
    float amp_v = 0.5f * vpp_v;
    if (dst == NULL || len == 0U || vref_v <= 0.1f || fs_hz <= 0.0f)
    {
        return;
    }

    for (uint16_t i = 0U; i < len; i++)
    {
        float phase = MEAS_TWO_PI_F * freq_hz * ((float)i / fs_hz);
        float v     = bias_v + amp_v * sinf(phase);
        float code_f = (v / vref_v) * 4095.0f + 0.5f;
        if (code_f < 0.0f)
        {
            code_f = 0.0f;
        }
        else if (code_f > 4095.0f)
        {
            code_f = 4095.0f;
        }
        dst[i] = (uint16_t)code_f;
    }
}

void Measurement_GenerateSimClipped(uint16_t *dst, uint16_t len)
{
    Measurement_GenerateSimSine(dst, len, 3.300f, 1.650f, 4.000f, 50.0f, 2000.0f);
}
