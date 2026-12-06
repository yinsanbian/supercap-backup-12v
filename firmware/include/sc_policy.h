#ifndef SC_POLICY_H
#define SC_POLICY_H

/* Protection limits retained from the supplied schematic brief/workflow. */
#define SC_CELL_OV_MV                 2600u
#define SC_PACK_OV_MV                10400u
#define SC_INPUT_OV_MV               14000u
#define SC_OUTPUT_OC_MA               3000u
#define SC_CAP_OT_DC                   550

/* Operating defaults, pending board/SIL timing and energy validation.
 * These are not silicon UVLO thresholds or a hardware protection guarantee.
 * See docs/control-policy.md for the origin and limits of every value. */
#define SC_INDUCTOR_OT_DC              550
#define SC_BOOT_VALID_MS               500u
#define SC_BOOT_TIMEOUT_MS            2000u
#define SC_CHARGE_STOP_CELL_MV        2500u
#define SC_CHARGE_RESTART_CELL_MV     2400u
#define SC_CHARGE_STOP_PACK_MV       10000u
#define SC_CHARGE_RESTART_PACK_MV     9600u
#define SC_BACKUP_STOP_PACK_MV        7800u
#define SC_BACKUP_REARM_PACK_MV       8000u
#define SC_BACKUP_MIN_CELL_MV         1000u
#define SC_BACKUP_REARM_CELL_MV       1100u
#define SC_MAIN_PG_SETTLE_MS           100u
#define SC_MAIN_PG_FAULT_MS             50u
#define SC_BACKUP_VOUT_SETTLE_MS        20u
#define SC_BACKUP_VOUT_FAULT_MS         30u
#define SC_BACKUP_VOUT_MIN_MV        11000u
#define SC_CLEAR_CELL_MAX_MV          2500u
#define SC_CLEAR_PACK_MAX_MV         10000u
#define SC_CLEAR_INPUT_MAX_MV        13500u
#define SC_CLEAR_TEMP_MAX_DC           500
#define SC_VDDA_MIN_MV                3000u
#define SC_VDDA_MAX_MV                3600u
#define SC_NOMINAL_CELL_F                5u
#define SC_NOMINAL_STORED_MJ          62500u
#define SC_NOMINAL_RESERVE_MJ         38025u

/* Light-load PFM/FPWM dynamic control thresholds (Competition 5.1). */
#define SC_LIGHT_LOAD_PFM_MAX_MA        250u
#define SC_BACKUP_FPWM_HOLD_MS           50u
#define SC_LIGHT_LOAD_PFM_MAX_PACK_MV  8800u

/* Online BMS capacitance & ESR identification bounds (Competition 5.2). */
#define SC_BMS_NOMINAL_CAP_MF          5000u
#define SC_BMS_MIN_VALID_CAP_MF        2000u
#define SC_BMS_MAX_VALID_CAP_MF       15000u
#define SC_BMS_NOMINAL_ESR_MOHM          36u
#define SC_BMS_MIN_DV_EST_MV            200u
#define SC_BMS_DEFAULT_ICHG_MA          950u

#endif
