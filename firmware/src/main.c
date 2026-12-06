#include "sc_board.h"
#include "sc_control.h"
#include "sc_measurements.h"
#include "sc_board_calibration.h"
#include <string.h>

#define SAMPLE_PERIOD_MS 10u
#define MAX_FRAME_AGE_MS 30u
#define STATUS_PERIOD_MS 1000u

static sc_control_t controller;
static sc_calibration_t calibration;
static sc_measurements_t measurements;
static sc_adc_frame_t latest_frame;
static sc_event_t log_snapshot[SC_EVENT_CAPACITY];
static uint8_t log_cursor,log_count;
static uint32_t next_log_ms;

static void field(const char *name, uint32_t value)
{
    board_uart_write(name);
    board_uart_u32(value);
}

static void print_status(void)
{
    const sc_outputs_t *out = sc_get_outputs(&controller);
    unsigned i;
    field("t=",board_millis());
    board_uart_write(" state="); board_uart_write(sc_state_name(out->state));
    field(" fault=",out->latched_faults);
    field(" valid=",measurements.valid ? 1u : 0u);
    field(" meas_error=",measurements.errors);
    field(" cal=",measurements.calibrated ? 1u : 0u);
    field(" control_ready=",sc_measurements_control_ready(&measurements,board_millis(),MAX_FRAME_AGE_MS) ? 1u:0u);
    board_uart_write(" cells_mV=");
    for (i=0u;i<4u;++i) {
        if (i!=0u) board_uart_write(",");
        board_uart_u32(measurements.cell_mv[i]);
    }
    field(" vin_mV=",measurements.vin_mv);
    field(" vout_mV=",measurements.vout_mv);
    field(" iout_mA=",measurements.iout_ma);
    board_uart_write(" tcap_dC="); board_uart_i32(measurements.temp_cap_dC);
    board_uart_write(" tind_dC="); board_uart_i32(measurements.temp_ind_dC);
    field(" vdda_mV=",measurements.vdda_mv);
    field(" soc_permille=",out->soc_permille);
    field(" estore_mJ_nominal=",out->stored_energy_mJ);
    field(" chg_dis=",out->chg_disable ? 1u:0u);
    field(" boost_dis=",out->boost_disable ? 1u:0u);
    field(" en1_low=",out->efuse1_hold_low ? 1u:0u);
    field(" en2_low=",out->efuse2_hold_low ? 1u:0u);
    field(" uart_drops=",board_uart_dropped());
    board_uart_write("\r\n");
}

static void start_log(void)
{
    log_count=sc_event_count(&controller);
    for (uint8_t i=0u;i<log_count;++i) (void)sc_event_peek(&controller,i,&log_snapshot[i]);
    log_cursor=0u;
    next_log_ms=board_millis()+20u;
    field("event_overwrites=",controller.events_dropped);
    board_uart_write("\r\n");
}

static void print_next_event(uint32_t now)
{
    const sc_event_t *event;
    if (log_cursor>=log_count || (int32_t)(now-next_log_ms)<0) return;
    event=&log_snapshot[log_cursor++];
    field("event t=",event->now_ms);
    field(" type=",(uint32_t)event->type);
    board_uart_write(" state="); board_uart_write(sc_state_name(event->state));
    field(" faults=",event->faults);
    board_uart_write("\r\n");
    next_log_ms=now+20u;
}

static void print_adc(void)
{
    field("adc t=",latest_frame.captured_ms);
    field(" ok=",latest_frame.conversion_ok ? 1u:0u);
    board_uart_write(" counts_IN0_to_8_IN13=");
    for (unsigned i=0u;i<SC_ADC_SCAN_CHANNELS;++i) {
        if (i!=0u) board_uart_write(",");
        board_uart_u32(latest_frame.count[i]);
    }
    field(" factory_vrefint_cal=",latest_frame.factory_vrefint_cal);
    board_uart_write("\r\n");
}

static void print_bms(void)
{
    const sc_bms_t *bms = sc_get_bms(&controller);
    unsigned i;
    field("pfm_mode=", bms->boost_pfm_mode ? 1u : 0u);
    field(" cap_learned=", bms->cap_learned ? 1u : 0u);
    field(" esr_learned=", bms->esr_learned ? 1u : 0u);
    board_uart_write(" cap_mF=");
    for (i = 0u; i < 4u; ++i) {
        if (i != 0u) board_uart_write(",");
        board_uart_u32(bms->cap_est_mF[i]);
    }
    board_uart_write(" esr_mOhm=");
    for (i = 0u; i < 4u; ++i) {
        if (i != 0u) board_uart_write(",");
        board_uart_u32(bms->esr_est_mohm[i]);
    }
    field(" soh_permille=", bms->soh_permille);
    field(" usable_mJ=", bms->est_usable_energy_mJ);
    field(" hold_est_ms=", bms->est_backup_time_ms);
    field(" nvm_faults=", bms->nvm_fault_records);
    field(" nvm_last_fault=", bms->nvm_last_fault_Code);
    board_uart_write("\r\n");
}

/* Commands cannot directly bypass safety or drive power outputs. CLEAR is a
 * one-shot request; the controller decides whether physical conditions allow it. */
static void command_process(const char *line, bool *clear_request)
{
    if (strcmp(line,"status")==0) print_status();
    else if (strcmp(line,"bms")==0) print_bms();
    else if (strcmp(line,"adc")==0) print_adc();
    else if (strcmp(line,"log")==0) start_log();
    else if (strcmp(line,"clear")==0) {
        *clear_request=true;
        board_uart_write("CLEAR requested; safety conditions and edge qualification apply.\r\n");
    } else if (strcmp(line,"help")==0) {
        board_uart_write("Commands: status, bms, adc, log (retain RAM events), clear, help. UART 115200 8N1.\r\n");
    } else if (*line!='\0') board_uart_write("ERR unknown command\r\n");
}

int main(void)
{
    uint32_t next_sample, next_status;
    char command[32];
    unsigned command_length=0u;
    bool command_overflow=false, clear_pending=false, adc_ok;
    board_init();
    calibration=sc_board_calibration;
    sc_init(&controller,board_millis());
    {
        uint32_t nvm_recs = 0u, nvm_flt = 0u;
        if (board_nvm_read(&nvm_recs, &nvm_flt)) {
            controller.bms.nvm_fault_records = nvm_recs;
            controller.bms.nvm_last_fault_Code = nvm_flt;
        }
    }
    if ((board_reset_flags() & ((1u<<28)|(1u<<29)|(1u<<30)))!=0u)
        sc_force_fault(&controller,SC_FAULT_RESET,board_millis());
    if (!calibration.calibrated)
        sc_force_fault(&controller,SC_FAULT_MEASUREMENT,board_millis());
    board_apply(sc_get_outputs(&controller));
    board_apply_bms(sc_get_bms(&controller));
    board_uart_write("Supercap G031 firmware v0.1; U5 option B; HSI16; calibration gate enabled.\r\n");
    board_uart_write("board_id=" SC_BOARD_ID "\r\n");
    if (!calibration.calibrated) board_uart_write("COMMISSIONING: calibration required; power outputs inhibited.\r\n");
    field("reset_flags=",board_reset_flags()); board_uart_write("\r\n");
    adc_ok=board_adc_init();
    if (!adc_ok) board_uart_write("ERR ADC initialization; power remains inhibited.\r\n");
    board_watchdog_start();
    next_sample=board_millis();
    next_status=next_sample+STATUS_PERIOD_MS;
    for (;;) {
        uint32_t now=board_millis();
        char c;
        if ((int32_t)(now-next_sample)>=0) {
            sc_adc_frame_t frame={0};
            sc_inputs_t inputs={0};
            const sc_outputs_t *outputs;
            unsigned i;
            next_sample=now+SAMPLE_PERIOD_MS;
            if (adc_ok) adc_ok=board_adc_read(&frame);
            if (!adc_ok) frame.conversion_ok=false;
            latest_frame=frame;
            sc_decode_frame(&frame,&calibration,&measurements);
            inputs.now_ms=board_millis();
            for (i=0u;i<4u;++i) inputs.cell_mv[i]=measurements.cell_mv[i];
            inputs.vin_mv=measurements.vin_mv;
            inputs.vout_mv=measurements.vout_mv;
            inputs.iout_ma=measurements.iout_ma;
            inputs.temp_cap_dC=measurements.temp_cap_dC;
            inputs.temp_ind_dC=measurements.temp_ind_dC;
            inputs.vdda_mv=measurements.vdda_mv;
            inputs.measurement_valid=sc_measurements_control_ready(&measurements,inputs.now_ms,MAX_FRAME_AGE_MS);
            inputs.manual_clear_request=clear_pending;
            clear_pending=false;
            board_read_digital(&inputs);
            outputs=sc_step(&controller,&inputs);
            board_apply(outputs);
            board_apply_bms(sc_get_bms(&controller));
            board_watchdog_feed();
        }
        /* Bounded command work preserves the ADC schedule even under RX flood. */
        for (unsigned count=0u;count<16u && board_uart_get(&c);++count) {
            if (c==0x18) { command_overflow=true; }
            else if (c=='\r' || c=='\n') {
                if (!command_overflow) {
                    command[command_length]='\0';
                    command_process(command,&clear_pending);
                } else board_uart_write("ERR command too long\r\n");
                command_length=0u;
                command_overflow=false;
            } else if ((unsigned char)c>=32u && (unsigned char)c<=126u) {
                if (command_length<sizeof(command)-1u && !command_overflow)
                    command[command_length++]=c;
                else command_overflow=true;
            }
        }
        if ((int32_t)(now-next_status)>=0) {
            print_status();
            next_status=now+STATUS_PERIOD_MS;
        }
        print_next_event(now);
        board_idle();
    }
}
