#include "sc_measurements.h"

#include <stddef.h>
#include <string.h>

/* Rounded 12-bit ADC counts at -20, -15, ... 125 C, generated from
 * R=10k*exp(3950*(1/T-1/298.15)); Rpullup=10k, same VDDA as ADC reference.
 * No floating point/log or uncalibrated 3.3V assumption in target code. */
static const uint16_t ntc_count[] = {
    3740, 3629, 3495, 3337, 3156, 2955, 2738, 2510, 2278, 2048,
    1825, 1614, 1419, 1241, 1081, 940, 815, 707, 613, 532,
    462, 401, 350, 305, 267, 234, 206, 181, 160, 142
};

static uint16_t clamp_u16(uint32_t value)
{
    return (uint16_t)(value > 65535u ? 65535u : value);
}

bool sc_measurements_control_ready(const sc_measurements_t *measurements,
                                   uint32_t now_ms, uint32_t maximum_age_ms)
{
    return measurements->valid && measurements->calibrated &&
           (uint32_t)(now_ms - measurements->captured_ms) <= maximum_age_ms;
}

void sc_calibration_nominal(sc_calibration_t *cal)
{
    unsigned i;
    memset(cal, 0, sizeof(*cal));
    for (i = 0u; i < SC_ADC_EXTERNAL_CHANNELS; ++i) {
        cal->gain_ppm[i] = 1000000u;
    }
    cal->calibrated = false;
}

bool sc_ntc_temperature(uint16_t count, int16_t *temperature_dC)
{
    unsigned i;
    const unsigned last = sizeof(ntc_count) / sizeof(ntc_count[0]) - 1u;
    if (count > ntc_count[0] || count < ntc_count[last]) {
        return false;
    }
    for (i = 0u; i < last; ++i) {
        if (count <= ntc_count[i] && count >= ntc_count[i + 1u]) {
            uint32_t span = (uint32_t)ntc_count[i] - ntc_count[i + 1u];
            uint32_t fraction = ((uint32_t)ntc_count[i] - count) * 50u;
            *temperature_dC = (int16_t)(-200 + (int)i * 50 + (int)((fraction + span / 2u) / span));
            return true;
        }
    }
    *temperature_dC = 1250;
    return true;
}

void sc_decode_frame(const sc_adc_frame_t *frame, const sc_calibration_t *cal,
                     sc_measurements_t *out)
{
    /* Divider reconstruction factors (x1000). */
#ifdef SC_ADC_DIVIDER_ACTUAL_20261129
    /* Actual soldered E24 resistors: R5=180k/1M, R7=750k/1M, R9=1.5M/1M,
     * R11=3.3M/1M, R13=430k/100k, R15=430k/100k. */
    static const uint32_t multiplier[6] = {1180u, 1750u, 2500u, 4300u, 5300u, 5300u};
#else
    /* From the original delivered schematic (E96). */
    static const uint32_t multiplier[6] = {1178u, 1732u, 2580u, 3490u, 5020u, 5020u};
#endif
    uint32_t taps[4] = {0u, 0u, 0u, 0u};
    uint32_t vdda;
    unsigned i;
    memset(out, 0, sizeof(*out));
    out->captured_ms = frame->captured_ms;
    out->calibrated = cal->calibrated;
    if (!frame->conversion_ok) {
        out->errors = SC_MEAS_CONVERSION;
        return;
    }
    if (frame->factory_vrefint_cal == 0u || frame->factory_vrefint_cal >= 4095u ||
        frame->count[9] < 100u || frame->count[9] >= 4095u) {
        out->errors = SC_MEAS_VREF;
        return;
    }
    vdda = (3000u * frame->factory_vrefint_cal + frame->count[9] / 2u) / frame->count[9];
    out->vdda_mv = clamp_u16(vdda);
    /* Keep the G031 ADC in its >=3.0V operating/calibration range; see ES0487. */
    if (vdda < 3000u || vdda > 3600u) {
        out->errors |= SC_MEAS_VDDA;
    }
    for (i = 0u; i < SC_ADC_EXTERNAL_CHANNELS; ++i) {
        int32_t pin;
        if (frame->count[i] > 4095u) {
            out->errors |= SC_MEAS_ADC_RANGE;
        }
        pin = (int32_t)(((uint64_t)frame->count[i] * vdda * cal->gain_ppm[i] + 2047500000ULL) / 4095000000ULL);
        pin += cal->offset_mv[i];
        /* A few millivolts below zero may be residual offset/quantization at
         * a discharged cell/current-zero point; clamp it, reject larger errors. */
        if (pin < -5 || pin >= (int32_t)vdda - 2) {
            out->errors |= SC_MEAS_ADC_RANGE;
        }
        out->pin_mv[i] = pin < 0 ? 0u : clamp_u16((uint32_t)pin);
        if (i < 4u) {
            taps[i] = ((uint32_t)out->pin_mv[i] * multiplier[i] + 500u) / 1000u;
        }
    }
    for (i = 0u; i < 4u; ++i) {
        uint32_t prior = i == 0u ? 0u : taps[i - 1u];
        if (taps[i] + 20u < prior) {
            out->errors |= SC_MEAS_TAP_ORDER;
        }
        out->cell_mv[i] = taps[i] > prior ? clamp_u16(taps[i] - prior) : 0u;
        if (out->cell_mv[i] > 3000u) {
            out->errors |= SC_MEAS_CELL_RANGE;
        }
    }
    out->vin_mv = clamp_u16(((uint32_t)out->pin_mv[4] * multiplier[4] + 500u) / 1000u);
    out->vout_mv = clamp_u16(((uint32_t)out->pin_mv[5] * multiplier[5] + 500u) / 1000u);
    {
        int32_t current_pin_mv = (int32_t)out->pin_mv[6] - cal->current_zero_mv;
        /* INA180A2 gain=50, RS1=10mOhm: 0.5mV per mA. */
        out->iout_ma = current_pin_mv > 0 ? clamp_u16((uint32_t)current_pin_mv * 2u) : 0u;
    }
    /* NTC calibration stays ratiometric: convert corrected pin voltage back to counts. */
    if (!sc_ntc_temperature(clamp_u16(((uint32_t)out->pin_mv[7] * 4095u + vdda/2u) / vdda), &out->temp_cap_dC) ||
        !sc_ntc_temperature(clamp_u16(((uint32_t)out->pin_mv[8] * 4095u + vdda/2u) / vdda), &out->temp_ind_dC)) {
        out->errors |= SC_MEAS_NTC_RANGE;
    }
    out->valid = out->errors == 0u;
}
