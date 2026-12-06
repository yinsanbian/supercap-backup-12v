#ifndef SC_BOARD_H
#define SC_BOARD_H

#include <stdbool.h>
#include <stdint.h>
#include "sc_measurements.h"
#include "sc_control.h"

void board_init(void);
bool board_adc_init(void);
bool board_adc_read(sc_adc_frame_t *frame);
uint32_t board_millis(void);
void board_idle(void);
void board_read_digital(sc_inputs_t *inputs);
void board_apply(const sc_outputs_t *outputs);
void board_apply_bms(const sc_bms_t *bms);
void board_safe_outputs(void);
bool board_nvm_read(uint32_t *records, uint32_t *last_fault);
void board_nvm_save_event(uint32_t records, uint32_t last_fault);
void board_watchdog_start(void);
void board_watchdog_feed(void);
uint32_t board_reset_flags(void);
void board_uart_write(const char *text);
void board_uart_u32(uint32_t value);
void board_uart_i32(int32_t value);
bool board_uart_get(char *ch);
uint32_t board_uart_dropped(void);

#endif
