#include "sc_control.h"

static uint32_t elapsed(uint32_t now, uint32_t since)
{
    return now - since;
}

static uint32_t pack_mv(const sc_inputs_t *in)
{
    uint32_t sum = 0u;
    unsigned i;
    for (i = 0u; i < 4u; ++i) sum += in->cell_mv[i];
    return sum;
}

static uint16_t max_cell_mv(const sc_inputs_t *in)
{
    uint16_t maximum = in->cell_mv[0];
    unsigned i;
    for (i = 1u; i < 4u; ++i)
        if (in->cell_mv[i] > maximum) maximum = in->cell_mv[i];
    return maximum;
}

static uint16_t min_cell_mv(const sc_inputs_t *in)
{
    uint16_t minimum = in->cell_mv[0];
    unsigned i;
    for (i = 1u; i < 4u; ++i)
        if (in->cell_mv[i] < minimum) minimum = in->cell_mv[i];
    return minimum;
}

static void event_push(sc_control_t *ctx, uint32_t now, sc_event_type_t type)
{
    uint8_t slot;
    if (ctx->event_count == SC_EVENT_CAPACITY) {
        ctx->event_read = (uint8_t)((ctx->event_read + 1u) % SC_EVENT_CAPACITY);
        ctx->event_count--;
        ctx->events_dropped++;
    }
    slot = (uint8_t)((ctx->event_read + ctx->event_count) % SC_EVENT_CAPACITY);
    ctx->events[slot].now_ms = now;
    ctx->events[slot].type = type;
    ctx->events[slot].state = ctx->out.state;
    ctx->events[slot].faults = ctx->out.latched_faults;
    ctx->event_count++;
}

static void state_set(sc_control_t *ctx, sc_state_t state, uint32_t now)
{
    if (ctx->out.state != state) {
        ctx->out.state = state;
        event_push(ctx, now, SC_EVENT_STATE);
    }
}

static void power_inhibit(sc_control_t *ctx, bool hold_efuses)
{
    ctx->out.chg_disable = true;
    ctx->out.boost_disable = true;
    ctx->out.efuse1_hold_low = hold_efuses;
    ctx->out.efuse2_hold_low = hold_efuses;
    ctx->out.led_backup = false;
    ctx->out.led_fault = hold_efuses;
    ctx->bms.boost_pfm_mode = false;
    ctx->bms.tracking_charge = false;
}

static void fault_latch(sc_control_t *ctx, uint32_t faults, uint32_t now)
{
    uint32_t added = faults & ~ctx->out.latched_faults;
    ctx->out.latched_faults |= faults;
    state_set(ctx, SC_STATE_FAULT, now);
    power_inhibit(ctx, true);
    if (added != 0u) {
        ctx->bms.nvm_fault_records++;
        ctx->bms.nvm_last_fault_Code = ctx->out.latched_faults;
        event_push(ctx, now, SC_EVENT_FAULT);
    }
}

static bool measurement_ok(const sc_inputs_t *in)
{
    return in->measurement_valid &&
           in->vdda_mv >= SC_VDDA_MIN_MV && in->vdda_mv <= SC_VDDA_MAX_MV;
}

/* State-independent faults remain testable even with both outputs inhibited.
 * PG/output-voltage tests are intentionally handled separately: a disabled
 * path has low PG/VOUT by construction and must not prevent a manual clear. */
static uint32_t measured_faults(const sc_inputs_t *in)
{
    uint32_t faults = 0u;
    if (max_cell_mv(in) >= SC_CELL_OV_MV) faults |= SC_FAULT_CELL_OV;
    if (pack_mv(in) >= SC_PACK_OV_MV) faults |= SC_FAULT_PACK_OV;
    if (in->temp_cap_dC >= SC_CAP_OT_DC) faults |= SC_FAULT_CAP_OT;
    if (in->temp_ind_dC >= SC_INDUCTOR_OT_DC) faults |= SC_FAULT_INDUCTOR_OT;
    if (in->vin_mv >= SC_INPUT_OV_MV) faults |= SC_FAULT_INPUT_OV;
    if (in->iout_ma >= SC_OUTPUT_OC_MA) faults |= SC_FAULT_OUTPUT_OC;
    if (!in->bus_ov_n) faults |= SC_FAULT_BUS_COMPARATOR;
    return faults;
}

static void update_energy(sc_control_t *ctx, const sc_inputs_t *in)
{
    uint64_t squared_sum = 0u;
    uint64_t energy;
    unsigned i;
    for (i = 0u; i < 4u; ++i)
        squared_sum += (uint64_t)in->cell_mv[i] * in->cell_mv[i];
    /* E[mJ] = C[F] * sum(V[mV]^2) / 2000, nominal 5 F per cell.
     * This is an uncalibrated voltage estimate, not measured capacity/SoH. */
    energy = squared_sum * SC_NOMINAL_CELL_F / 2000u;
    ctx->out.stored_energy_mJ = (uint32_t)energy;
    if (energy <= SC_NOMINAL_RESERVE_MJ) ctx->out.soc_permille = 0u;
    else if (energy >= SC_NOMINAL_STORED_MJ) ctx->out.soc_permille = 1000u;
    else ctx->out.soc_permille = (uint16_t)(
        (energy - SC_NOMINAL_RESERVE_MJ) * 1000u /
        (SC_NOMINAL_STORED_MJ - SC_NOMINAL_RESERVE_MJ));
}

static bool clear_is_safe(const sc_inputs_t *in)
{
    return measurement_ok(in) && in->bus_ov_n &&
           max_cell_mv(in) <= SC_CLEAR_CELL_MAX_MV &&
           pack_mv(in) <= SC_CLEAR_PACK_MAX_MV &&
           in->vin_mv <= SC_CLEAR_INPUT_MAX_MV &&
           in->temp_cap_dC <= SC_CLEAR_TEMP_MAX_DC &&
           in->temp_ind_dC <= SC_CLEAR_TEMP_MAX_DC &&
           in->iout_ma < SC_OUTPUT_OC_MA;
}

static void restart_qualification(sc_control_t *ctx, uint32_t now)
{
    ctx->qualified = false;
    ctx->valid_timer_active = false;
    ctx->boot_started_ms = now;
    ctx->main_timer_active = false;
    ctx->main_bad_active = false;
    ctx->backup_timer_active = false;
    ctx->backup_bad_active = false;
    ctx->charge_full = false;
    ctx->backup_ready = false;
    state_set(ctx, SC_STATE_BOOT_WAIT, now);
    power_inhibit(ctx, false);
}

static void update_bms_and_pfm(sc_control_t *ctx, const sc_inputs_t *in, sc_state_t prev_state)
{
    unsigned i;
    uint64_t stored_mJ = 0u;
    uint16_t min_cap_mF = ctx->bms.cap_est_mF[0];
    uint32_t esr_sum_mohm = 0u;
    uint32_t reserve_mJ;
    uint32_t esr_loss_mJ;
    uint32_t dt_ms = elapsed(in->now_ms, ctx->bms.last_step_ms);
    if (dt_ms > 100u) dt_ms = 100u;

    /* 1. Online capacitance identification (C = dQ / dV during CC charge). */
    if (ctx->out.state == SC_STATE_CHARGING && !ctx->out.chg_disable &&
        min_cell_mv(in) >= 500u && max_cell_mv(in) <= 2450u) {
        if (!ctx->bms.tracking_charge) {
            for (i = 0u; i < 4u; ++i) ctx->bms.charge_start_mv[i] = in->cell_mv[i];
            ctx->bms.charge_accum_mAs = 0u;
            ctx->bms.tracking_charge = true;
        } else {
            bool all_risen = true;
            ctx->bms.charge_accum_mAs += (SC_BMS_DEFAULT_ICHG_MA * dt_ms) / 1000u;
            for (i = 0u; i < 4u; ++i) {
                if (in->cell_mv[i] < (uint16_t)(ctx->bms.charge_start_mv[i] + SC_BMS_MIN_DV_EST_MV)) {
                    all_risen = false;
                    break;
                }
            }
            if (all_risen && ctx->bms.charge_accum_mAs > 0u) {
                for (i = 0u; i < 4u; ++i) {
                    uint32_t dv_mv = (uint32_t)(in->cell_mv[i] - ctx->bms.charge_start_mv[i]);
                    uint32_t c_mF = (uint32_t)(((uint64_t)ctx->bms.charge_accum_mAs * 1000ULL) / dv_mv);
                    if (c_mF < SC_BMS_MIN_VALID_CAP_MF) c_mF = SC_BMS_MIN_VALID_CAP_MF;
                    if (c_mF > SC_BMS_MAX_VALID_CAP_MF) c_mF = SC_BMS_MAX_VALID_CAP_MF;
                    if (!ctx->bms.cap_learned)
                        ctx->bms.cap_est_mF[i] = (uint16_t)c_mF;
                    else
                        ctx->bms.cap_est_mF[i] = (uint16_t)((ctx->bms.cap_est_mF[i] + c_mF) / 2u);
                    ctx->bms.charge_start_mv[i] = in->cell_mv[i];
                }
                ctx->bms.cap_learned = true;
                ctx->bms.charge_accum_mAs = 0u;
            }
        }
    } else {
        ctx->bms.tracking_charge = false;
    }

    /* 2. Online ESR identification (ESR = dV / dI on backup load step). */
    if ((prev_state == SC_STATE_STANDBY || prev_state == SC_STATE_CHARGING) &&
        ctx->out.state == SC_STATE_BACKUP &&
        in->iout_ma >= 500u && ctx->bms.pre_step_mv[0] > 1500u) {
        uint32_t p_mv = pack_mv(in);
        uint32_t i_bus_ma = ((uint32_t)in->vout_mv * in->iout_ma) / (p_mv > 1000u ? p_mv : 8000u);
        uint32_t denom = (i_bus_ma > 100u) ? i_bus_ma : 1000u;
        bool updated = false;
        for (i = 0u; i < 4u; ++i) {
            if (ctx->bms.pre_step_mv[i] > in->cell_mv[i]) {
                uint32_t dv_mv = (uint32_t)(ctx->bms.pre_step_mv[i] - in->cell_mv[i]);
                uint32_t esr = (dv_mv * 1000u) / denom;
                if (esr < 10u) esr = 10u;
                if (esr > 200u) esr = 200u;
                ctx->bms.esr_est_mohm[i] = (uint16_t)esr;
                updated = true;
            }
        }
        if (updated) ctx->bms.esr_learned = true;
    }
    if (ctx->out.state == SC_STATE_STANDBY || ctx->out.state == SC_STATE_CHARGING) {
        for (i = 0u; i < 4u; ++i) ctx->bms.pre_step_mv[i] = in->cell_mv[i];
    }

    /* 3. Calibrated energy, SOH, and predicted 12W backup hold duration. */
    for (i = 0u; i < 4u; ++i) {
        uint64_t v_mv = (uint64_t)in->cell_mv[i];
        stored_mJ += ((uint64_t)ctx->bms.cap_est_mF[i] * v_mv * v_mv) / 2000000ULL;
        if (ctx->bms.cap_est_mF[i] < min_cap_mF) min_cap_mF = ctx->bms.cap_est_mF[i];
        esr_sum_mohm += ctx->bms.esr_est_mohm[i];
    }
    ctx->bms.est_stored_energy_mJ = (uint32_t)stored_mJ;
    ctx->bms.soh_permille = (uint16_t)(((uint32_t)min_cap_mF * 1000u) / SC_BMS_NOMINAL_CAP_MF);
    reserve_mJ = ((uint32_t)min_cap_mF * SC_NOMINAL_RESERVE_MJ) / SC_BMS_NOMINAL_CAP_MF;
    esr_loss_mJ = esr_sum_mohm * 2u;
    if (ctx->bms.est_stored_energy_mJ > reserve_mJ + esr_loss_mJ)
        ctx->bms.est_usable_energy_mJ = ctx->bms.est_stored_energy_mJ - reserve_mJ - esr_loss_mJ;
    else
        ctx->bms.est_usable_energy_mJ = 0u;
    ctx->bms.est_backup_time_ms = (uint32_t)(((uint64_t)ctx->bms.est_usable_energy_mJ * 1000ULL) / 13115ULL);

    /* 4. Dynamic light-load PFM vs low-ripple FPWM selection.
     * Keep FPWM during CHARGING/STANDBY and high-VBUS backup so VBOOST never
     * bursts above 12.0V mains or exceeds 50mV ripple; enable Auto-PFM only in
     * BACKUP after 50ms settle when load <= 250mA and pack <= 8800mV. */
    if (!ctx->out.boost_disable && ctx->out.state == SC_STATE_BACKUP &&
        elapsed(in->now_ms, ctx->backup_started_ms) >= SC_BACKUP_FPWM_HOLD_MS &&
        in->iout_ma <= SC_LIGHT_LOAD_PFM_MAX_MA &&
        pack_mv(in) <= SC_LIGHT_LOAD_PFM_MAX_PACK_MV) {
        ctx->bms.boost_pfm_mode = true;
    } else {
        ctx->bms.boost_pfm_mode = false;
    }

    ctx->bms.last_step_ms = in->now_ms;
}

void sc_init(sc_control_t *ctx, uint32_t now_ms)
{
    unsigned i;
    *ctx = (sc_control_t){0};
    ctx->out.state = SC_STATE_BOOT_WAIT;
    for (i = 0u; i < 4u; ++i) {
        ctx->bms.cap_est_mF[i] = SC_BMS_NOMINAL_CAP_MF;
        ctx->bms.esr_est_mohm[i] = SC_BMS_NOMINAL_ESR_MOHM;
    }
    ctx->bms.soh_permille = 1000u;
    ctx->bms.last_step_ms = now_ms;
    restart_qualification(ctx, now_ms);
    event_push(ctx, now_ms, SC_EVENT_STATE);
}

void sc_force_fault(sc_control_t *ctx, uint32_t faults, uint32_t now_ms)
{
    if (faults != 0u) fault_latch(ctx, faults, now_ms);
}

static uint32_t path_faults(sc_control_t *ctx, const sc_inputs_t *in)
{
    uint32_t faults = 0u;
    if (in->vin_ok) {
        ctx->backup_timer_active = false;
        ctx->backup_bad_active = false;
        if (!ctx->main_timer_active) {
            ctx->main_started_ms = in->now_ms;
            ctx->main_timer_active = true;
        }
        if (elapsed(in->now_ms, ctx->main_started_ms) >= SC_MAIN_PG_SETTLE_MS) {
            if (!in->pg_main) {
                if (!ctx->main_bad_active) {
                    ctx->main_bad_started_ms = in->now_ms;
                    ctx->main_bad_active = true;
                }
                if (elapsed(in->now_ms, ctx->main_bad_started_ms) >= SC_MAIN_PG_FAULT_MS)
                    faults |= SC_FAULT_MAIN_PATH;
            } else ctx->main_bad_active = false;
        }
    } else {
        ctx->main_timer_active = false;
        ctx->main_bad_active = false;
        if (ctx->backup_ready) {
            if (!ctx->backup_timer_active) {
                ctx->backup_started_ms = in->now_ms;
                ctx->backup_timer_active = true;
            }
            if (elapsed(in->now_ms, ctx->backup_started_ms) >= SC_BACKUP_VOUT_SETTLE_MS) {
                if (in->vout_mv < SC_BACKUP_VOUT_MIN_MV) {
                    if (!ctx->backup_bad_active) {
                        ctx->backup_bad_started_ms = in->now_ms;
                        ctx->backup_bad_active = true;
                    }
                    if (elapsed(in->now_ms, ctx->backup_bad_started_ms) >= SC_BACKUP_VOUT_FAULT_MS)
                        faults |= SC_FAULT_BACKUP_OUTPUT;
                } else ctx->backup_bad_active = false;
            }
        } else {
            ctx->backup_timer_active = false;
            ctx->backup_bad_active = false;
        }
    }
    return faults;
}

const sc_outputs_t *sc_step(sc_control_t *ctx, const sc_inputs_t *in)
{
    bool valid = measurement_ok(in);
    bool clear_edge = in->manual_clear_request && !ctx->clear_was_high;
    sc_state_t prev_state = ctx->out.state;
    uint32_t faults = 0u;
    uint32_t total = pack_mv(in);
    uint16_t highest = max_cell_mv(in);
    uint16_t lowest = min_cell_mv(in);
    ctx->clear_was_high = in->manual_clear_request;
    if (valid) update_energy(ctx, in);

    if (valid) faults = measured_faults(in);
    if (!valid && (ctx->qualified ||
        elapsed(in->now_ms, ctx->boot_started_ms) >= SC_BOOT_TIMEOUT_MS))
        faults |= SC_FAULT_MEASUREMENT;
    if (faults != 0u) fault_latch(ctx, faults, in->now_ms);

    if (ctx->out.latched_faults != 0u) {
        if (clear_edge) {
            if (clear_is_safe(in)) {
                ctx->out.latched_faults = 0u;
                restart_qualification(ctx, in->now_ms);
                event_push(ctx, in->now_ms, SC_EVENT_CLEAR);
            } else event_push(ctx, in->now_ms, SC_EVENT_CLEAR_REJECTED);
        }
        ctx->bms.last_step_ms = in->now_ms;
        return &ctx->out;
    }

    if (!ctx->qualified) {
        power_inhibit(ctx, false);
        if (!valid) ctx->valid_timer_active = false;
        else if (!ctx->valid_timer_active) {
            ctx->valid_started_ms = in->now_ms;
            ctx->valid_timer_active = true;
        } else if (elapsed(in->now_ms, ctx->valid_started_ms) >= SC_BOOT_VALID_MS) {
            ctx->qualified = true;
        }
        if (!ctx->qualified) {
            ctx->bms.last_step_ms = in->now_ms;
            return &ctx->out;
        }
    }

    if (total <= SC_BACKUP_STOP_PACK_MV || lowest <= SC_BACKUP_MIN_CELL_MV)
        ctx->backup_ready = false;
    else if (total >= SC_BACKUP_REARM_PACK_MV && lowest >= SC_BACKUP_REARM_CELL_MV &&
             (in->vin_ok || ctx->out.state == SC_STATE_BOOT_WAIT))
        ctx->backup_ready = true;

    if (highest >= SC_CHARGE_STOP_CELL_MV || total >= SC_CHARGE_STOP_PACK_MV)
        ctx->charge_full = true;
    else if (highest <= SC_CHARGE_RESTART_CELL_MV && total <= SC_CHARGE_RESTART_PACK_MV)
        ctx->charge_full = false;

    faults = path_faults(ctx, in);
    if (faults != 0u) {
        fault_latch(ctx, faults, in->now_ms);
        ctx->bms.last_step_ms = in->now_ms;
        return &ctx->out;
    }

    ctx->out.efuse1_hold_low = false;
    ctx->out.efuse2_hold_low = false;
    ctx->out.led_fault = false;
    ctx->out.boost_disable = !ctx->backup_ready;
    ctx->out.chg_disable = !in->vin_ok || ctx->charge_full;
    ctx->out.led_backup = !in->vin_ok && ctx->backup_ready;
    if (in->vin_ok)
        state_set(ctx, ctx->charge_full ? SC_STATE_STANDBY : SC_STATE_CHARGING, in->now_ms);
    else
        state_set(ctx, ctx->backup_ready ? SC_STATE_BACKUP : SC_STATE_DEPLETED, in->now_ms);

    if (valid)
        update_bms_and_pfm(ctx, in, prev_state);
    else
        ctx->bms.last_step_ms = in->now_ms;

    return &ctx->out;
}

const sc_outputs_t *sc_get_outputs(const sc_control_t *ctx)
{
    return &ctx->out;
}

const sc_bms_t *sc_get_bms(const sc_control_t *ctx)
{
    return &ctx->bms;
}

bool sc_event_pop(sc_control_t *ctx, sc_event_t *event)
{
    if (ctx->event_count == 0u) return false;
    *event = ctx->events[ctx->event_read];
    ctx->event_read = (uint8_t)((ctx->event_read + 1u) % SC_EVENT_CAPACITY);
    ctx->event_count--;
    return true;
}

uint8_t sc_event_count(const sc_control_t *ctx)
{
    return ctx->event_count;
}

bool sc_event_peek(const sc_control_t *ctx, uint8_t oldest_index, sc_event_t *event)
{
    uint8_t slot;
    if (oldest_index >= ctx->event_count) return false;
    slot = (uint8_t)((ctx->event_read + oldest_index) % SC_EVENT_CAPACITY);
    *event = ctx->events[slot];
    return true;
}

const char *sc_state_name(sc_state_t state)
{
    switch (state) {
    case SC_STATE_BOOT_WAIT: return "BOOT_WAIT";
    case SC_STATE_CHARGING: return "CHARGING";
    case SC_STATE_STANDBY: return "STANDBY";
    case SC_STATE_BACKUP: return "BACKUP";
    case SC_STATE_DEPLETED: return "DEPLETED";
    case SC_STATE_FAULT: return "FAULT";
    default: return "UNKNOWN";
    }
}
