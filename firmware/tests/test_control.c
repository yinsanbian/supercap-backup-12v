#include "sc_control.h"
#include <stdio.h>
#include <string.h>

#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
    return false; } } while (0)

static sc_inputs_t nominal(void)
{
    sc_inputs_t in = {0};
    unsigned i;
    for (i = 0u; i < 4u; ++i) in.cell_mv[i] = 2400u;
    in.vin_mv = 12000u;
    in.vout_mv = 11900u;
    in.iout_ma = 1000u;
    in.temp_cap_dC = 250;
    in.temp_ind_dC = 300;
    in.vdda_mv = 3300u;
    in.measurement_valid = true;
    in.vin_ok = true;
    in.bus_ov_n = true;
    in.pg_main = true;
    return in;
}

static void cells(sc_inputs_t *in, uint16_t mv)
{
    unsigned i;
    for (i = 0u; i < 4u; ++i) in->cell_mv[i] = mv;
}

static const sc_outputs_t *at(sc_control_t *ctx, sc_inputs_t *in, uint32_t time_ms)
{
    in->now_ms = time_ms;
    return sc_step(ctx, in);
}

static void boot(sc_control_t *ctx, sc_inputs_t *in)
{
    sc_init(ctx, 0u);
    (void)at(ctx, in, 0u);
    (void)at(ctx, in, SC_BOOT_VALID_MS);
}

static bool inhibited(const sc_outputs_t *out)
{
    return out->chg_disable && out->boost_disable && out->efuse1_hold_low &&
           out->efuse2_hold_low && out->led_fault && !out->led_backup;
}

static bool startup_qualification(void)
{
    sc_control_t ctx;
    sc_inputs_t in = nominal();
    const sc_outputs_t *out;
    sc_init(&ctx, 0u);
    CHECK(sc_get_outputs(&ctx)->state == SC_STATE_BOOT_WAIT);
    CHECK(ctx.out.chg_disable && ctx.out.boost_disable);
    in.measurement_valid = false;
    CHECK(at(&ctx, &in, 100u)->state == SC_STATE_BOOT_WAIT);
    in.measurement_valid = true;
    CHECK(at(&ctx, &in, 200u)->state == SC_STATE_BOOT_WAIT);
    in.measurement_valid = false;
    CHECK(at(&ctx, &in, 400u)->state == SC_STATE_BOOT_WAIT);
    in.measurement_valid = true;
    CHECK(at(&ctx, &in, 500u)->state == SC_STATE_BOOT_WAIT);
    CHECK(at(&ctx, &in, 999u)->state == SC_STATE_BOOT_WAIT);
    out = at(&ctx, &in, 1000u);
    CHECK(out->state == SC_STATE_CHARGING && !out->chg_disable && !out->boost_disable);
    CHECK(!out->efuse1_hold_low && !out->efuse2_hold_low && out->latched_faults == 0u);
    return true;
}

static bool startup_timeout(void)
{
    sc_control_t ctx;
    sc_inputs_t in = nominal();
    sc_init(&ctx, 0u);
    in.measurement_valid = false;
    CHECK(at(&ctx, &in, 1999u)->latched_faults == 0u);
    CHECK(at(&ctx, &in, 2000u)->latched_faults == SC_FAULT_MEASUREMENT);
    CHECK(inhibited(&ctx.out));
    return true;
}

static bool reset_cause_inhibit_and_explicit_clear(void)
{
    sc_control_t ctx;
    sc_inputs_t in = nominal();
    sc_init(&ctx, 0u);
    sc_force_fault(&ctx, 0u, 0u);
    CHECK(ctx.out.state == SC_STATE_BOOT_WAIT);
    sc_force_fault(&ctx, SC_FAULT_RESET, 0u);
    CHECK(ctx.out.state == SC_STATE_FAULT && ctx.out.latched_faults == SC_FAULT_RESET);
    CHECK(inhibited(&ctx.out));
    CHECK(at(&ctx, &in, 10000u)->state == SC_STATE_FAULT);
    in.manual_clear_request = true;
    CHECK(at(&ctx, &in, 10010u)->state == SC_STATE_BOOT_WAIT);
    CHECK(ctx.out.latched_faults == 0u && ctx.out.chg_disable && ctx.out.boost_disable);
    CHECK(at(&ctx, &in, 10020u)->state == SC_STATE_BOOT_WAIT);
    CHECK(at(&ctx, &in, 10519u)->state == SC_STATE_BOOT_WAIT);
    CHECK(at(&ctx, &in, 10520u)->state == SC_STATE_CHARGING);
    return true;
}

static bool boot_critical_fault_immediate(void)
{
    sc_control_t ctx;
    sc_inputs_t in = nominal();
    sc_init(&ctx, 0u);
    in.cell_mv[2] = 2600u;
    CHECK(at(&ctx, &in, 0u)->latched_faults == SC_FAULT_CELL_OV);
    CHECK(inhibited(&ctx.out));
    return true;
}

static bool charge_hysteresis(void)
{
    sc_control_t ctx;
    sc_inputs_t in = nominal();
    boot(&ctx, &in);
    cells(&in, 2500u);
    CHECK(at(&ctx, &in, 510u)->state == SC_STATE_STANDBY);
    CHECK(ctx.out.chg_disable && !ctx.out.boost_disable && !ctx.out.latched_faults);
    cells(&in, 2450u);
    CHECK(at(&ctx, &in, 520u)->state == SC_STATE_STANDBY);
    cells(&in, 2401u);
    CHECK(at(&ctx, &in, 530u)->chg_disable);
    cells(&in, 2400u);
    CHECK(at(&ctx, &in, 540u)->state == SC_STATE_CHARGING);
    CHECK(!ctx.out.chg_disable && !ctx.out.latched_faults);
    return true;
}

static bool weak_cell_normal_stop(void)
{
    sc_control_t ctx;
    sc_inputs_t in = nominal();
    boot(&ctx, &in);
    cells(&in, 1800u);
    in.cell_mv[0] = 2500u; /* Pack only 7.9 V: total CV cannot protect weak cell. */
    CHECK(at(&ctx, &in, 510u)->chg_disable);
    CHECK(ctx.out.state == SC_STATE_STANDBY && ctx.out.latched_faults == 0u);
    in.cell_mv[0] = 2600u;
    CHECK(at(&ctx, &in, 520u)->latched_faults == SC_FAULT_CELL_OV);
    CHECK(inhibited(&ctx.out));
    return true;
}

static bool loss_backup_depletion_recharge(void)
{
    sc_control_t ctx;
    sc_inputs_t in = nominal();
    boot(&ctx, &in);
    in.vin_ok = false;
    in.vin_mv = 0u;
    in.pg_main = false;
    in.vout_mv = 11600u;
    CHECK(at(&ctx, &in, 510u)->state == SC_STATE_BACKUP);
    CHECK(ctx.out.chg_disable && !ctx.out.boost_disable && ctx.out.led_backup);
    CHECK(!ctx.out.efuse2_hold_low);
    cells(&in, 1950u);
    CHECK(at(&ctx, &in, 520u)->state == SC_STATE_DEPLETED);
    CHECK(ctx.out.boost_disable && !ctx.out.latched_faults);
    cells(&in, 2100u); /* ESR relaxation alone must not repeatedly restart boost. */
    CHECK(at(&ctx, &in, 530u)->state == SC_STATE_DEPLETED);
    in.vin_ok = true;
    in.vin_mv = 12000u;
    in.pg_main = true;
    CHECK(at(&ctx, &in, 540u)->state == SC_STATE_CHARGING);
    CHECK(!ctx.out.boost_disable && !ctx.out.chg_disable);
    return true;
}

static bool cold_start_from_charged_caps(void)
{
    sc_control_t ctx;
    sc_inputs_t in = nominal();
    in.vin_ok = false;
    in.vin_mv = 0u;
    in.pg_main = false;
    in.vout_mv = 11600u;
    boot(&ctx, &in);
    CHECK(ctx.out.state == SC_STATE_BACKUP && !ctx.out.boost_disable);
    return true;
}

static bool single_cell_discharge_guard(void)
{
    sc_control_t ctx;
    sc_inputs_t in = nominal();
    boot(&ctx, &in);
    in.vin_ok = false;
    in.vin_mv = 0u;
    in.vout_mv = 11600u;
    cells(&in, 2500u);
    in.cell_mv[0] = 1000u;
    CHECK(at(&ctx, &in, 510u)->state == SC_STATE_DEPLETED);
    CHECK(ctx.out.boost_disable && ctx.out.latched_faults == 0u);
    return true;
}

static bool zero_bank_charges_without_backup(void)
{
    sc_control_t ctx;
    sc_inputs_t in = nominal();
    cells(&in, 0u);
    boot(&ctx, &in);
    CHECK(ctx.out.state == SC_STATE_CHARGING && !ctx.out.chg_disable && ctx.out.boost_disable);
    CHECK(ctx.out.stored_energy_mJ == 0u && ctx.out.soc_permille == 0u);
    in.vin_ok = false;
    in.vin_mv = 0u;
    CHECK(at(&ctx, &in, 510u)->state == SC_STATE_DEPLETED);
    return true;
}

static bool critical_fault_boundaries(void)
{
    static const uint32_t expected[] = {
        SC_FAULT_CELL_OV, SC_FAULT_PACK_OV | SC_FAULT_CELL_OV,
        SC_FAULT_CAP_OT, SC_FAULT_INDUCTOR_OT, SC_FAULT_INPUT_OV,
        SC_FAULT_OUTPUT_OC, SC_FAULT_BUS_COMPARATOR, SC_FAULT_MEASUREMENT,
        SC_FAULT_MEASUREMENT
    };
    unsigned k;
    for (k = 0u; k < sizeof(expected)/sizeof(expected[0]); ++k) {
        sc_control_t ctx;
        sc_inputs_t in = nominal();
        boot(&ctx, &in);
        switch (k) {
        case 0: in.cell_mv[3] = 2600u; break;
        case 1: cells(&in, 2600u); break;
        case 2: in.temp_cap_dC = 550; break;
        case 3: in.temp_ind_dC = 550; break;
        case 4: in.vin_mv = 14000u; break;
        case 5: in.iout_ma = 3000u; break;
        case 6: in.bus_ov_n = false; break;
        case 7: in.vdda_mv = 2999u; break;
        default: in.vdda_mv = 3601u; break;
        }
        CHECK(at(&ctx, &in, 510u)->latched_faults == expected[k]);
        CHECK(inhibited(&ctx.out));
        CHECK(at(&ctx, &in, 10000u)->latched_faults == expected[k]);
    }
    return true;
}

static bool below_protection_boundaries(void)
{
    sc_control_t ctx;
    sc_inputs_t in = nominal();
    boot(&ctx, &in);
    in.cell_mv[0] = 2599u;
    in.temp_cap_dC = 549;
    in.temp_ind_dC = 549;
    in.vin_mv = 13999u;
    in.iout_ma = 2999u;
    CHECK(at(&ctx, &in, 510u)->latched_faults == 0u);
    CHECK(ctx.out.chg_disable); /* normal 2.5 V charge cutoff already applies */
    return true;
}

static bool invalid_data_latches_after_boot(void)
{
    sc_control_t ctx;
    sc_inputs_t in = nominal();
    uint32_t old_energy;
    boot(&ctx, &in);
    old_energy = ctx.out.stored_energy_mJ;
    in.measurement_valid = false;
    cells(&in, 0u);
    CHECK(at(&ctx, &in, 501u)->latched_faults == SC_FAULT_MEASUREMENT);
    CHECK(inhibited(&ctx.out));
    CHECK(ctx.out.stored_energy_mJ == old_energy); /* not silently a zero-SOC update */
    return true;
}

static bool explicit_clear_edge_and_requalification(void)
{
    sc_control_t ctx;
    sc_inputs_t in = nominal();
    boot(&ctx, &in);
    in.cell_mv[0] = 2600u;
    (void)at(&ctx, &in, 510u);
    in.manual_clear_request = true;
    CHECK(at(&ctx, &in, 520u)->state == SC_STATE_FAULT); /* active fault blocks clear */
    in.cell_mv[0] = 2400u;
    CHECK(at(&ctx, &in, 530u)->state == SC_STATE_FAULT); /* held request is not a new retry */
    in.manual_clear_request = false;
    (void)at(&ctx, &in, 540u);
    in.manual_clear_request = true;
    CHECK(at(&ctx, &in, 550u)->state == SC_STATE_BOOT_WAIT);
    CHECK(ctx.out.latched_faults == 0u && ctx.out.chg_disable && ctx.out.boost_disable);
    CHECK(at(&ctx, &in, 560u)->state == SC_STATE_BOOT_WAIT);
    CHECK(at(&ctx, &in, 1059u)->state == SC_STATE_BOOT_WAIT);
    CHECK(at(&ctx, &in, 1060u)->state == SC_STATE_CHARGING);
    in.iout_ma = 3000u;
    CHECK(at(&ctx, &in, 1070u)->state == SC_STATE_FAULT);
    in.iout_ma = 0u;
    CHECK(at(&ctx, &in, 1080u)->state == SC_STATE_FAULT); /* still held high */
    return true;
}

static bool clear_requires_recovery_margin(void)
{
    unsigned k;
    for (k = 0u; k < 5u; ++k) {
        sc_control_t ctx;
        sc_inputs_t in = nominal();
        boot(&ctx, &in);
        in.iout_ma = 3000u;
        (void)at(&ctx, &in, 510u);
        in.iout_ma = 0u;
        switch (k) {
        case 0: in.cell_mv[0] = 2501u; break;
        case 1: in.temp_cap_dC = 501; break;
        case 2: in.temp_ind_dC = 501; break;
        case 3: in.vin_mv = 13501u; break;
        default: in.measurement_valid = false; break;
        }
        in.manual_clear_request = true;
        CHECK(at(&ctx, &in, 520u)->state == SC_STATE_FAULT);
        CHECK(inhibited(&ctx.out));
    }
    return true;
}

static bool main_pg_settle_and_debounce(void)
{
    sc_control_t ctx;
    sc_inputs_t in = nominal();
    boot(&ctx, &in);
    in.pg_main = false;
    CHECK(at(&ctx, &in, 501u)->latched_faults == 0u);
    CHECK(at(&ctx, &in, 599u)->latched_faults == 0u);
    CHECK(at(&ctx, &in, 600u)->latched_faults == 0u);
    CHECK(at(&ctx, &in, 649u)->latched_faults == 0u);
    CHECK(at(&ctx, &in, 650u)->latched_faults == SC_FAULT_MAIN_PATH);
    CHECK(inhibited(&ctx.out));
    return true;
}

static bool main_pg_intermittent_recovers(void)
{
    sc_control_t ctx;
    sc_inputs_t in = nominal();
    boot(&ctx, &in);
    in.pg_main = false;
    (void)at(&ctx, &in, 600u);
    in.pg_main = true;
    CHECK(at(&ctx, &in, 640u)->latched_faults == 0u);
    in.pg_main = false;
    (void)at(&ctx, &in, 650u);
    CHECK(at(&ctx, &in, 699u)->latched_faults == 0u);
    CHECK(at(&ctx, &in, 700u)->latched_faults == SC_FAULT_MAIN_PATH);
    return true;
}

static bool backup_output_undervoltage_latches(void)
{
    sc_control_t ctx;
    sc_inputs_t in = nominal();
    boot(&ctx, &in);
    in.vin_ok = false;
    in.vin_mv = 0u;
    in.pg_main = false;
    in.vout_mv = 10999u;
    CHECK(at(&ctx, &in, 510u)->state == SC_STATE_BACKUP);
    CHECK(at(&ctx, &in, 529u)->latched_faults == 0u);
    CHECK(at(&ctx, &in, 530u)->latched_faults == 0u);
    CHECK(at(&ctx, &in, 559u)->latched_faults == 0u);
    CHECK(at(&ctx, &in, 560u)->latched_faults == SC_FAULT_BACKUP_OUTPUT);
    CHECK(inhibited(&ctx.out));
    in.vout_mv = 0u; /* Low while disabled must not itself make manual clear impossible. */
    in.iout_ma = 0u;
    in.manual_clear_request = true;
    CHECK(at(&ctx, &in, 570u)->state == SC_STATE_BOOT_WAIT);
    return true;
}

static bool backup_output_recovers_before_debounce(void)
{
    sc_control_t ctx;
    sc_inputs_t in = nominal();
    boot(&ctx, &in);
    in.vin_ok = false;
    in.vin_mv = 0u;
    in.pg_main = false;
    in.vout_mv = 10999u;
    (void)at(&ctx, &in, 510u);
    (void)at(&ctx, &in, 530u);
    in.vout_mv = 11000u;
    CHECK(at(&ctx, &in, 559u)->latched_faults == 0u);
    CHECK(at(&ctx, &in, 600u)->state == SC_STATE_BACKUP);
    in.vin_ok = true;
    in.vin_mv = 12000u;
    CHECK(at(&ctx, &in, 610u)->state == SC_STATE_CHARGING);
    CHECK(at(&ctx, &in, 709u)->latched_faults == 0u);
    (void)at(&ctx, &in, 710u);
    CHECK(at(&ctx, &in, 759u)->latched_faults == 0u);
    CHECK(at(&ctx, &in, 760u)->latched_faults == SC_FAULT_MAIN_PATH);
    return true;
}

static bool clock_wraparound(void)
{
    sc_control_t ctx;
    sc_inputs_t in = nominal();
    uint32_t start = UINT32_MAX - 100u;
    sc_init(&ctx, start);
    CHECK(at(&ctx, &in, start)->state == SC_STATE_BOOT_WAIT);
    CHECK(at(&ctx, &in, start + 499u)->state == SC_STATE_BOOT_WAIT);
    CHECK(at(&ctx, &in, start + 500u)->state == SC_STATE_CHARGING);
    in.pg_main = false;
    (void)at(&ctx, &in, start + 600u);
    CHECK(at(&ctx, &in, start + 649u)->latched_faults == 0u);
    CHECK(at(&ctx, &in, start + 650u)->latched_faults == SC_FAULT_MAIN_PATH);
    return true;
}

static bool energy_units_and_clamping(void)
{
    sc_control_t ctx;
    sc_inputs_t in = nominal();
    cells(&in, 2500u);
    boot(&ctx, &in);
    CHECK(ctx.out.stored_energy_mJ == 62500u && ctx.out.soc_permille == 1000u);
    cells(&in, 1950u);
    (void)at(&ctx, &in, 510u);
    CHECK(ctx.out.stored_energy_mJ == 38025u && ctx.out.soc_permille == 0u);
    cells(&in, 2250u);
    (void)at(&ctx, &in, 520u);
    CHECK(ctx.out.stored_energy_mJ == 50625u && ctx.out.soc_permille == 514u);
    return true;
}

static bool event_ring_retains_newest(void)
{
    sc_control_t ctx;
    sc_inputs_t in = nominal();
    sc_event_t event;
    uint32_t last_time = 0u;
    unsigned k, popped = 0u;
    boot(&ctx, &in);
    for (k = 0u; k < 40u; ++k) {
        cells(&in, k % 2u ? 2400u : 2500u);
        (void)at(&ctx, &in, 510u + k * 10u);
    }
    CHECK(sc_event_count(&ctx) == SC_EVENT_CAPACITY && ctx.events_dropped > 0u);
    CHECK(sc_event_peek(&ctx, SC_EVENT_CAPACITY - 1u, &event));
    CHECK(event.now_ms == 900u && sc_event_count(&ctx) == SC_EVENT_CAPACITY);
    CHECK(!sc_event_peek(&ctx, SC_EVENT_CAPACITY, &event));
    while (sc_event_pop(&ctx, &event)) {
        CHECK(event.now_ms >= last_time);
        last_time = event.now_ms;
        ++popped;
    }
    CHECK(popped == SC_EVENT_CAPACITY && last_time == 900u);
    CHECK(!sc_event_pop(&ctx, &event));
    return true;
}

static void input_for_state(sc_inputs_t *in, sc_state_t state)
{
    *in = nominal();
    switch (state) {
    case SC_STATE_STANDBY: cells(in, 2500u); break;
    case SC_STATE_BACKUP:
        in->vin_ok = false; in->vin_mv = 0u;
        in->pg_main = false; in->vout_mv = 11600u; break;
    case SC_STATE_DEPLETED:
        cells(in, 1900u); in->vin_ok = false; in->vin_mv = 0u;
        in->pg_main = false; in->vout_mv = 0u; break;
    default: break;
    }
}

static bool specified_state_transitions(void)
{
    static const sc_state_t boots[] = {
        SC_STATE_CHARGING, SC_STATE_STANDBY, SC_STATE_BACKUP, SC_STATE_DEPLETED
    };
    static const sc_state_t edges[][2] = {
        {SC_STATE_CHARGING, SC_STATE_STANDBY},
        {SC_STATE_CHARGING, SC_STATE_BACKUP},
        {SC_STATE_CHARGING, SC_STATE_DEPLETED},
        {SC_STATE_STANDBY, SC_STATE_CHARGING},
        {SC_STATE_STANDBY, SC_STATE_BACKUP},
        {SC_STATE_STANDBY, SC_STATE_DEPLETED},
        {SC_STATE_BACKUP, SC_STATE_CHARGING},
        {SC_STATE_BACKUP, SC_STATE_STANDBY},
        {SC_STATE_BACKUP, SC_STATE_DEPLETED},
        {SC_STATE_DEPLETED, SC_STATE_CHARGING},
        {SC_STATE_DEPLETED, SC_STATE_STANDBY}
    };
    unsigned k;
    for (k = 0u; k < sizeof(boots)/sizeof(boots[0]); ++k) {
        sc_control_t ctx;
        sc_inputs_t in;
        input_for_state(&in, boots[k]);
        boot(&ctx, &in);
        CHECK(ctx.out.state == boots[k]);
        /* Every operating state must transition into latched fault. */
        in.temp_cap_dC = 550;
        CHECK(at(&ctx, &in, 510u)->state == SC_STATE_FAULT);
        CHECK(inhibited(&ctx.out));
    }
    for (k = 0u; k < sizeof(edges)/sizeof(edges[0]); ++k) {
        sc_control_t ctx;
        sc_inputs_t in;
        input_for_state(&in, edges[k][0]);
        boot(&ctx, &in);
        CHECK(ctx.out.state == edges[k][0]);
        input_for_state(&in, edges[k][1]);
        CHECK(at(&ctx, &in, 510u)->state == edges[k][1]);
        CHECK(ctx.out.latched_faults == 0u);
    }
    CHECK(strcmp(sc_state_name(SC_STATE_BOOT_WAIT), "BOOT_WAIT") == 0);
    CHECK(strcmp(sc_state_name(SC_STATE_FAULT), "FAULT") == 0);
    CHECK(strcmp(sc_state_name((sc_state_t)99), "UNKNOWN") == 0);
    return true;
}

static bool distinct_faults_are_logged_once(void)
{
    sc_control_t ctx;
    sc_inputs_t in = nominal();
    sc_event_t event;
    unsigned fault_events = 0u;
    boot(&ctx, &in);
    in.cell_mv[0] = 2600u;
    (void)at(&ctx, &in, 510u);
    (void)at(&ctx, &in, 520u);
    in.temp_cap_dC = 550;
    (void)at(&ctx, &in, 530u);
    CHECK(ctx.out.latched_faults == (SC_FAULT_CELL_OV | SC_FAULT_CAP_OT));
    while (sc_event_pop(&ctx, &event))
        if (event.type == SC_EVENT_FAULT) ++fault_events;
    CHECK(fault_events == 2u);
    return true;
}

static uint32_t random_next(uint32_t *rng)
{
    *rng = *rng * 1664525u + 1013904223u;
    return *rng;
}

static bool randomized_output_invariants(void)
{
    sc_control_t ctx;
    sc_inputs_t in = nominal();
    uint32_t rng = 0x61088u;
    unsigned k, i;
    boot(&ctx, &in);
    for (k = 0u; k < 20000u; ++k) {
        for (i = 0u; i < 4u; ++i) in.cell_mv[i] = (uint16_t)(random_next(&rng) % 2801u);
        in.vin_ok = (random_next(&rng) & 1u) != 0u;
        in.vin_mv = (uint16_t)(random_next(&rng) % 15001u);
        in.vout_mv = (uint16_t)(random_next(&rng) % 13001u);
        in.iout_ma = (uint16_t)(random_next(&rng) % 3501u);
        in.temp_cap_dC = (int16_t)(random_next(&rng) % 701u);
        in.temp_ind_dC = (int16_t)(random_next(&rng) % 701u);
        in.manual_clear_request = (k % 17u) == 0u;
        in.measurement_valid = (k % 37u) != 0u;
        (void)at(&ctx, &in, 510u + k * 10u);
        CHECK(ctx.out.soc_permille <= 1000u);
        CHECK(ctx.event_count <= SC_EVENT_CAPACITY);
        if (ctx.out.latched_faults != 0u) CHECK(inhibited(&ctx.out));
        if (!ctx.out.chg_disable) CHECK(in.vin_ok && !ctx.out.latched_faults);
        if (ctx.out.led_backup) CHECK(!ctx.out.boost_disable && ctx.out.state == SC_STATE_BACKUP);
    }
    return true;
}

static bool light_load_pfm_fpwm_dynamic_switching(void)
{
    sc_control_t ctx;
    sc_inputs_t in = nominal();
    boot(&ctx, &in);
    CHECK(ctx.out.state == SC_STATE_CHARGING);
    CHECK(sc_get_bms(&ctx)->boost_pfm_mode == false);
    cells(&in, 2500u);
    CHECK(at(&ctx, &in, 510u)->state == SC_STATE_STANDBY);
    CHECK(sc_get_bms(&ctx)->boost_pfm_mode == false);
    in.vin_ok = false;
    in.iout_ma = 1000u;
    cells(&in, 2100u);
    CHECK(at(&ctx, &in, 520u)->state == SC_STATE_BACKUP);
    CHECK(sc_get_bms(&ctx)->boost_pfm_mode == false);
    in.iout_ma = 100u;
    CHECK(at(&ctx, &in, 560u)->state == SC_STATE_BACKUP);
    CHECK(sc_get_bms(&ctx)->boost_pfm_mode == false);
    CHECK(at(&ctx, &in, 580u)->state == SC_STATE_BACKUP);
    CHECK(sc_get_bms(&ctx)->boost_pfm_mode == true);
    in.iout_ma = 1000u;
    CHECK(at(&ctx, &in, 590u)->state == SC_STATE_BACKUP);
    CHECK(sc_get_bms(&ctx)->boost_pfm_mode == false);
    return true;
}

static bool bms_online_capacitance_and_esr_estimation(void)
{
    sc_control_t ctx;
    sc_inputs_t in = nominal();
    uint32_t t_ms;
    uint16_t v_mv = 1500u;
    unsigned step;
    cells(&in, v_mv);
    boot(&ctx, &in);
    t_ms = SC_BOOT_VALID_MS;
    for (step = 0u; step < 12u; ++step) {
        t_ms += 100u;
        v_mv = (uint16_t)(v_mv + 20u);
        cells(&in, v_mv);
        (void)at(&ctx, &in, t_ms);
    }
    CHECK(sc_get_bms(&ctx)->cap_learned == true);
    CHECK(sc_get_bms(&ctx)->cap_est_mF[0] >= 4000u && sc_get_bms(&ctx)->cap_est_mF[0] <= 6000u);
    cells(&in, 2480u);
    t_ms += 100u;
    (void)at(&ctx, &in, t_ms);
    CHECK(ctx.out.state == SC_STATE_CHARGING);
    cells(&in, 2500u);
    t_ms += 100u;
    (void)at(&ctx, &in, t_ms);
    CHECK(ctx.out.state == SC_STATE_STANDBY);
    cells(&in, 2480u);
    t_ms += 100u;
    (void)at(&ctx, &in, t_ms);
    in.vin_ok = false;
    in.vout_mv = 11760u;
    in.iout_ma = 1000u;
    cells(&in, 2430u);
    t_ms += 10u;
    CHECK(at(&ctx, &in, t_ms)->state == SC_STATE_BACKUP);
    CHECK(sc_get_bms(&ctx)->esr_learned == true);
    CHECK(sc_get_bms(&ctx)->esr_est_mohm[0] >= 20u && sc_get_bms(&ctx)->esr_est_mohm[0] <= 80u);
    CHECK(sc_get_bms(&ctx)->est_backup_time_ms >= 1000u);
    return true;
}

static bool bms_nvm_fault_tracking(void)
{
    sc_control_t ctx;
    sc_inputs_t in = nominal();
    boot(&ctx, &in);
    CHECK(sc_get_bms(&ctx)->nvm_fault_records == 0u);
    in.vin_mv = 14200u;
    (void)at(&ctx, &in, 510u);
    CHECK(ctx.out.state == SC_STATE_FAULT);
    CHECK(sc_get_bms(&ctx)->nvm_fault_records == 1u);
    CHECK((sc_get_bms(&ctx)->nvm_last_fault_Code & SC_FAULT_INPUT_OV) != 0u);
    return true;
}

typedef bool (*test_fn_t)(void);
typedef struct { const char *name; test_fn_t run; } test_entry_t;

int main(void)
{
    static const test_entry_t tests[] = {
        {"startup_qualification", startup_qualification},
        {"startup_timeout", startup_timeout},
        {"reset_cause_inhibit_and_explicit_clear", reset_cause_inhibit_and_explicit_clear},
        {"boot_critical_fault_immediate", boot_critical_fault_immediate},
        {"charge_hysteresis", charge_hysteresis},
        {"weak_cell_normal_stop", weak_cell_normal_stop},
        {"loss_backup_depletion_recharge", loss_backup_depletion_recharge},
        {"cold_start_from_charged_caps", cold_start_from_charged_caps},
        {"single_cell_discharge_guard", single_cell_discharge_guard},
        {"zero_bank_charges_without_backup", zero_bank_charges_without_backup},
        {"critical_fault_boundaries", critical_fault_boundaries},
        {"below_protection_boundaries", below_protection_boundaries},
        {"invalid_data_latches_after_boot", invalid_data_latches_after_boot},
        {"explicit_clear_edge_and_requalification", explicit_clear_edge_and_requalification},
        {"clear_requires_recovery_margin", clear_requires_recovery_margin},
        {"main_pg_settle_and_debounce", main_pg_settle_and_debounce},
        {"main_pg_intermittent_recovers", main_pg_intermittent_recovers},
        {"backup_output_undervoltage_latches", backup_output_undervoltage_latches},
        {"backup_output_recovers_before_debounce", backup_output_recovers_before_debounce},
        {"clock_wraparound", clock_wraparound},
        {"energy_units_and_clamping", energy_units_and_clamping},
        {"event_ring_retains_newest", event_ring_retains_newest},
        {"distinct_faults_are_logged_once", distinct_faults_are_logged_once},
        {"specified_state_transitions", specified_state_transitions},
        {"randomized_output_invariants", randomized_output_invariants},
        {"light_load_pfm_fpwm_dynamic_switching", light_load_pfm_fpwm_dynamic_switching},
        {"bms_online_capacitance_and_esr_estimation", bms_online_capacitance_and_esr_estimation},
        {"bms_nvm_fault_tracking", bms_nvm_fault_tracking}
    };
    unsigned i, failed = 0u;
    printf("{\"suite\":\"control_core\",\"tests\":[");
    for (i = 0u; i < sizeof(tests)/sizeof(tests[0]); ++i) {
        bool passed = tests[i].run();
        if (!passed) ++failed;
        printf("%s{\"name\":\"%s\",\"passed\":%s}",
               i == 0u ? "" : ",", tests[i].name, passed ? "true" : "false");
    }
    printf("],\"passed\":%u,\"failed\":%u}\n", i - failed, failed);
    return failed == 0u ? 0 : 1;
}
