#ifndef SC_CONTROL_H
#define SC_CONTROL_H

#include <stdbool.h>
#include <stdint.h>
#include "sc_policy.h"

typedef enum {
    SC_STATE_BOOT_WAIT = 0,
    SC_STATE_CHARGING,
    SC_STATE_STANDBY,
    SC_STATE_BACKUP,
    SC_STATE_DEPLETED,
    SC_STATE_FAULT
} sc_state_t;

typedef enum {
    SC_FAULT_NONE          = 0u,
    SC_FAULT_MEASUREMENT   = 1u << 0,
    SC_FAULT_CELL_OV       = 1u << 1,
    SC_FAULT_PACK_OV       = 1u << 2,
    SC_FAULT_CAP_OT        = 1u << 3,
    SC_FAULT_INDUCTOR_OT   = 1u << 4,
    SC_FAULT_INPUT_OV      = 1u << 5,
    SC_FAULT_OUTPUT_OC     = 1u << 6,
    SC_FAULT_MAIN_PATH     = 1u << 7,
    SC_FAULT_BACKUP_OUTPUT = 1u << 8,
    SC_FAULT_BUS_COMPARATOR= 1u << 9,
    SC_FAULT_RESET         = 1u << 10
} sc_fault_t;

typedef struct {
    uint32_t now_ms;
    uint16_t cell_mv[4];
    uint16_t vin_mv;
    uint16_t vout_mv;
    uint16_t iout_ma;
    int16_t temp_cap_dC;
    int16_t temp_ind_dC;
    uint16_t vdda_mv;
    /* False on stale/incomplete/implausible ADC, not just a zero reading. */
    bool measurement_valid;
    bool vin_ok;
    bool bus_ov_n;
    bool pg_main;
    /* Rising edge; a held-high request never causes repeated retry. */
    bool manual_clear_request;
} sc_inputs_t;

typedef struct {
    bool chg_disable;
    bool boost_disable;
    /* True drives Q2/Q3 HIGH, pulling eFuse EN LOW. Holding LOW is an
     * intentional software inhibit as well as the hardware latch reset. */
    bool efuse1_hold_low;
    bool efuse2_hold_low;
    bool led_backup;
    bool led_fault;
    sc_state_t state;
    uint32_t latched_faults;
    uint16_t soc_permille;
    uint32_t stored_energy_mJ;
} sc_outputs_t;

typedef enum {
    SC_EVENT_STATE = 1,
    SC_EVENT_FAULT,
    SC_EVENT_CLEAR,
    SC_EVENT_CLEAR_REJECTED
} sc_event_type_t;

typedef struct {
    uint32_t now_ms;
    sc_event_type_t type;
    sc_state_t state;
    uint32_t faults;
} sc_event_t;

#define SC_EVENT_CAPACITY 16u

typedef struct {
    bool boost_pfm_mode;           /* True = Auto-PFM light-load save; False = FPWM low-ripple */
    bool cap_learned;              /* True once online dQ/dV capacitance estimate converged */
    bool esr_learned;              /* True once online dV/dI ESR step estimate converged */
    uint16_t cap_est_mF[4];        /* Per-cell estimated capacitance in mF */
    uint16_t esr_est_mohm[4];      /* Per-cell estimated ESR in mOhm */
    uint16_t soh_permille;         /* Minimum cell capacity health ratio in permille */
    uint32_t est_stored_energy_mJ; /* Stored energy calculated from cap_est_mF[0..3] */
    uint32_t est_usable_energy_mJ; /* Usable energy above 7.8V cutoff minus ESR loss */
    uint32_t est_backup_time_ms;   /* Predicted 12V/1A backup hold duration in ms */
    uint32_t charge_accum_mAs;     /* Accumulated charge integral during current ramp */
    uint16_t charge_start_mv[4];   /* Cell voltages at start of dQ/dV estimation window */
    uint16_t pre_step_mv[4];       /* Cell voltages prior to load/charge current step */
    bool tracking_charge;          /* Internal state flag for dQ/dV window */
    uint32_t last_step_ms;         /* Timestamp of previous sc_step for dQ integration */
    uint32_t nvm_fault_records;    /* Count of fault snapshots committed to non-volatile log */
    uint32_t nvm_last_fault_Code;  /* Most recent fault code committed to non-volatile log */
} sc_bms_t;

/* Single-threaded caller owns this context. ADC IRQ must publish its frame
 * to the main loop, not call sc_step concurrently. Time is monotonic modulo
 * uint32_t; call gaps must stay below 2^31 ms. */
typedef struct {
    sc_outputs_t out;
    uint32_t boot_started_ms;
    uint32_t valid_started_ms;
    uint32_t main_started_ms;
    uint32_t main_bad_started_ms;
    uint32_t backup_started_ms;
    uint32_t backup_bad_started_ms;
    bool valid_timer_active;
    bool qualified;
    bool charge_full;
    bool backup_ready;
    bool main_timer_active;
    bool main_bad_active;
    bool backup_timer_active;
    bool backup_bad_active;
    bool clear_was_high;
    sc_event_t events[SC_EVENT_CAPACITY];
    uint8_t event_read;
    uint8_t event_count;
    uint32_t events_dropped;
    sc_bms_t bms;
} sc_control_t;

void sc_init(sc_control_t *ctx, uint32_t now_ms);
/* Board reset-cause handling may latch RESET before applying any outputs. */
void sc_force_fault(sc_control_t *ctx, uint32_t faults, uint32_t now_ms);
const sc_outputs_t *sc_step(sc_control_t *ctx, const sc_inputs_t *in);
const sc_outputs_t *sc_get_outputs(const sc_control_t *ctx);
const sc_bms_t *sc_get_bms(const sc_control_t *ctx);
bool sc_event_pop(sc_control_t *ctx, sc_event_t *event);
uint8_t sc_event_count(const sc_control_t *ctx);
bool sc_event_peek(const sc_control_t *ctx, uint8_t oldest_index, sc_event_t *event);
const char *sc_state_name(sc_state_t state);

#endif
