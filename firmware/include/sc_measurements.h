#ifndef SC_MEASUREMENTS_H
#define SC_MEASUREMENTS_H

#include <stdbool.h>
#include <stdint.h>

/* Hardware scan order: IN0..IN8, then internal VREFINT (IN13). */
enum { SC_ADC_EXTERNAL_CHANNELS = 9, SC_ADC_SCAN_CHANNELS = 10 };

typedef struct {
    uint16_t count[SC_ADC_SCAN_CHANNELS];
    uint16_t factory_vrefint_cal;
    uint32_t captured_ms;
    bool conversion_ok;
} sc_adc_frame_t;

typedef struct {
    /* Corrections apply to ADC pin voltages before divider reconstruction. */
    uint32_t gain_ppm[SC_ADC_EXTERNAL_CHANNELS];
    int16_t offset_mv[SC_ADC_EXTERNAL_CHANNELS];
    int16_t current_zero_mv;
    bool calibrated;
} sc_calibration_t;

enum {
    SC_MEAS_CONVERSION = 1u << 0,
    SC_MEAS_VREF = 1u << 1,
    SC_MEAS_VDDA = 1u << 2,
    SC_MEAS_ADC_RANGE = 1u << 3,
    SC_MEAS_TAP_ORDER = 1u << 4,
    SC_MEAS_NTC_RANGE = 1u << 5,
    SC_MEAS_CELL_RANGE = 1u << 6
};

typedef struct {
    uint16_t cell_mv[4];
    uint16_t vin_mv;
    uint16_t vout_mv;
    uint16_t iout_ma;
    int16_t temp_cap_dC;
    int16_t temp_ind_dC;
    uint16_t vdda_mv;
    uint16_t pin_mv[SC_ADC_EXTERNAL_CHANNELS];
    uint32_t captured_ms;
    uint32_t errors;
    bool valid;
    bool calibrated;
} sc_measurements_t;

void sc_calibration_nominal(sc_calibration_t *cal);
void sc_decode_frame(const sc_adc_frame_t *frame, const sc_calibration_t *cal,
                     sc_measurements_t *out);
/* Ratiometric 10k/10k B3950 conversion; table includes -20..125 C. */
bool sc_ntc_temperature(uint16_t count, int16_t *temperature_dC);
bool sc_measurements_control_ready(const sc_measurements_t *measurements,
                                   uint32_t now_ms, uint32_t maximum_age_ms);

#endif
