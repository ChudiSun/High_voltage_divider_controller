/**
  ******************************************************************************
  * @file    measurement.c
  * @brief   AC RMS, frequency estimation, diagnostics, and SIM injection.
  ******************************************************************************
  */

#include "measurement.h"
#include <math.h>
#include <string.h>

#define MEAS_TWO_PI_F 6.283185307f

static float estimate_frequency_and_window(const uint16_t *samples,
                                           uint16_t        len,
                                           double          mean_d,
                                           uint16_t        min_d,
                                           uint16_t        max_d,
                                           float           fs_hz,
                                           uint16_t       *first_idx_out,
                                           uint16_t       *last_idx_out)
{
    uint16_t pp = max_d - min_d;
    double hyst;
    double low_thresh;
    uint8_t armed = 0U;
    uint16_t cross_cnt = 0U;
    double first_t = 0.0;
    double last_t  = 0.0;
    uint16_t first_idx = 0U;
    uint16_t last_idx  = 0U;

    if (pp < MEAS_MIN_AC_PP_CODES || len < 4U || fs_hz <= 0.0f)
    {
        return 0.0f;
    }

    /* 10% peak-to-peak hysteresis prevents noise chatter near zero-crossing */
    hyst = 0.10 * (double)pp;
    if (hyst < 6.0)
    {
        hyst = 6.0;
    }
    low_thresh = mean_d - hyst;

    for (uint16_t i = 0U; i < len; i++)
    {
        double cur = (double)samples[i];
        if (cur < low_thresh)
        {
            armed = 1U;
        }
        else if (armed != 0U && i > 0U && cur >= mean_d)
        {
            double prev = (double)samples[i - 1U];
            if (prev < mean_d && cur > prev)
            {
                double frac    = (mean_d - prev) / (cur - prev);
                double t_cross = (double)(i - 1U) + frac;
                if (cross_cnt == 0U)
                {
                    first_t   = t_cross;
                    first_idx = i;
                }
                last_t   = t_cross;
                last_idx = i;
                cross_cnt++;
                armed    = 0U;
            }
        }
    }

    if (cross_cnt < 2U || last_t <= first_t)
    {
        return 0.0f;
    }

    if (cross_cnt >= 3U && first_idx_out != NULL && last_idx_out != NULL &&
        last_idx > (uint16_t)(first_idx + 16U))
    {
        *first_idx_out = first_idx;
        *last_idx_out  = last_idx;
    }

    return (float)(((double)(cross_cnt - 1U) * (double)fs_hz) / (last_t - first_t));
}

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
    uint16_t win_start = 0U;
    uint16_t win_end   = 0U;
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

    /* Pass 1: full-block integer accumulation for DC mean, extremes & clipping */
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

    /* Frequency estimation via interpolated zero-crossings */
    out->freq_hz = estimate_frequency_and_window(blk->samples,
                                                 blk->len,
                                                 mean_d,
                                                 min_d,
                                                 max_d,
                                                 (float)BSP_ADC_SAMPLE_RATE_HZ,
                                                 &win_start,
                                                 &win_end);

    /* Align RMS window to full integer cycles when clean periodic AC is present */
    if (clip_cnt < MEAS_CLIP_MIN_SAMPLES && win_end > win_start)
    {
        uint32_t win_sum_d  = 0U;
        uint64_t win_sum_d2 = 0ULL;
        for (uint16_t i = win_start; i < win_end; i++)
        {
            uint16_t d = blk->samples[i];
            win_sum_d  += (uint32_t)d;
            win_sum_d2 += (uint64_t)d * (uint64_t)d;
        }
        n      = (double)(win_end - win_start);
        mean_d = (double)win_sum_d / n;
        var_d  = ((double)win_sum_d2 / n) - (mean_d * mean_d);
    }
    else
    {
        var_d = ((double)sum_d2 / n) - (mean_d * mean_d);
    }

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
