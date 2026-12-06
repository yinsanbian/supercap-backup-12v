#include "sc_measurements.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

static uint16_t adc_mv(unsigned mv)
{
    return (uint16_t)((mv * 4095u + 1650u) / 3300u);
}

static sc_adc_frame_t nominal(void)
{
    sc_adc_frame_t f={{0},1500u,123u,true};
    static const unsigned pin_mv[9]={2122u,2887u,2907u,2865u,2390u,2390u,500u,1650u,1650u};
    for (unsigned i=0u;i<9u;++i) f.count[i]=adc_mv(pin_mv[i]);
    f.count[9]=1364u;
    return f;
}

static void test_nominal(void)
{
    sc_adc_frame_t frame=nominal();
    sc_calibration_t cal;
    sc_measurements_t m;
    sc_calibration_nominal(&cal);
    sc_decode_frame(&frame,&cal,&m);
    assert(m.valid && m.errors==0u && !m.calibrated);
    assert(m.vdda_mv>=3298u && m.vdda_mv<=3301u);
    for (unsigned i=0u;i<4u;++i) assert(m.cell_mv[i]>=2490u && m.cell_mv[i]<=2510u);
    assert(m.vin_mv>=11985u && m.vin_mv<=12015u);
    assert(m.vout_mv>=11985u && m.vout_mv<=12015u);
    assert(m.iout_ma>=996u && m.iout_ma<=1004u);
    assert(m.temp_cap_dC>=249 && m.temp_cap_dC<=251);
    assert(m.temp_ind_dC>=249 && m.temp_ind_dC<=251);
    assert(m.captured_ms==123u);
    assert(!sc_measurements_control_ready(&m,123u,30u));
    m.calibrated=true;
    assert(sc_measurements_control_ready(&m,153u,30u));
    assert(!sc_measurements_control_ready(&m,154u,30u));
    m.captured_ms=0xFFFFFFF0u;
    assert(sc_measurements_control_ready(&m,4u,30u));
    m.valid=false;
    assert(!sc_measurements_control_ready(&m,4u,30u));
}

static void test_faults(void)
{
    sc_adc_frame_t f=nominal();
    sc_calibration_t cal;
    sc_measurements_t m;
    sc_calibration_nominal(&cal);
    f.conversion_ok=false;
    sc_decode_frame(&f,&cal,&m); assert(!m.valid && (m.errors&SC_MEAS_CONVERSION));
    f=nominal(); f.count[9]=0u;
    sc_decode_frame(&f,&cal,&m); assert(!m.valid && (m.errors&SC_MEAS_VREF));
    f=nominal(); f.count[9]=1600u;
    sc_decode_frame(&f,&cal,&m); assert(!m.valid && (m.errors&SC_MEAS_VDDA));
    f=nominal(); f.count[1]=500u;
    sc_decode_frame(&f,&cal,&m); assert(!m.valid && (m.errors&SC_MEAS_TAP_ORDER));
    f=nominal(); f.count[7]=4095u;
    sc_decode_frame(&f,&cal,&m); assert(!m.valid && (m.errors&SC_MEAS_NTC_RANGE));
    f=nominal(); f.count[8]=0u;
    sc_decode_frame(&f,&cal,&m); assert(!m.valid && (m.errors&SC_MEAS_NTC_RANGE));
    f=nominal(); f.count[4]=4095u;
    sc_decode_frame(&f,&cal,&m); assert(!m.valid && (m.errors&SC_MEAS_ADC_RANGE));
    f=nominal(); for (unsigned i=0u;i<4u;++i) f.count[i]=0u;
    sc_decode_frame(&f,&cal,&m); assert(m.valid && m.cell_mv[3]==0u);
    f=nominal(); cal.current_zero_mv=20;
    sc_decode_frame(&f,&cal,&m); assert(m.iout_ma>=956u && m.iout_ma<=964u);
    f=nominal(); f.count[6]=0u; cal.offset_mv[6]=-1;
    sc_decode_frame(&f,&cal,&m); assert(m.valid && m.iout_ma==0u);
    cal.offset_mv[6]=-6;
    sc_decode_frame(&f,&cal,&m); assert(!m.valid && (m.errors&SC_MEAS_ADC_RANGE));
}

static void test_ntc(void)
{
    int16_t temperature;
    for (int t=-20;t<=125;++t) {
        double r=exp(3950.0*(1.0/(t+273.15)-1.0/298.15));
        uint16_t raw=(uint16_t)lround(4095.0*r/(1.0+r));
        assert(sc_ntc_temperature(raw,&temperature));
        assert(abs(temperature-t*10)<=6);
    }
    assert(sc_ntc_temperature(940u,&temperature) && temperature==550);
    assert(!sc_ntc_temperature(0u,&temperature));
    assert(!sc_ntc_temperature(4095u,&temperature));
}

int main(void)
{
    test_nominal(); test_faults(); test_ntc();
    puts("PASS measurement conversion, VREFINT, divider reconstruction, current, NTC -20..125C, invalid-input handling");
    return 0;
}
