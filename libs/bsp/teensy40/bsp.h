/**
 * @file bsp.h
 * @brief Board support for the Teensy 4.0 dev board (pin map + board bring-up).
 *
 * Everything that is board-specific (pin numbers, LED polarity, debug port) lives here so
 * the application never references raw pin numbers or Teensy core APIs.
 */
#ifndef BSP_H
#define BSP_H

#include <stdbool.h>
#include <stdint.h>

#include "hal_adc.h"

/* ---- Pin map (Teensy 4.0) ---------------------------------------------------------- */
#define BSP_PIN_LED_STATUS 13U /**< On-board orange LED (GPIO2_IO03 / GPIO7 fast), active high */

/* Analog inputs. Teensy 4.0 pins are 3.3 V max - NOT 5 V tolerant.
 * Reserved (keep free): 18/19 = I2C0 SDA/SCL (INA228), 22/23 = CAN1 TX/RX (telemetry). */
#define BSP_PIN_ANALOG_A0 14U /**< A0, pad GPIO_AD_B1_02, ADC1_IN7 / ADC2_IN7 */

/** A0 analog input: sensor/current-sense amp output, 0..3.3 V. Sampled on ADC1. */
extern const hal_adc_input_t BSP_ADC_INPUT_A0;

/* ---- Board bring-up ---------------------------------------------------------------- */
void bsp_init(void);

/* ---- Status LED -------------------------------------------------------------------- */
void bsp_led_set(bool on);
void bsp_led_toggle(void);

/* ---- Time -------------------------------------------------------------------------- */
uint32_t bsp_millis(void);
void     bsp_delay_ms(uint32_t ms);

/* ---- System ------------------------------------------------------------------------ */
uint32_t bsp_cpu_freq_hz(void);
uint32_t bsp_cpu_id(void);            /**< ARM SCB->CPUID (part + revision) */
float    bsp_cpu_temperature_c(void); /**< i.MX RT1062 die temperature in degrees C */
void     bsp_enter_bootloader(void) __attribute__((noreturn));
void     bsp_idle(void);              /**< Background housekeeping, call from the main loop */

/* ---- Debug console (native USB CDC, appears as a COM port) ------------------------- */
bool bsp_debug_is_connected(void);                 /**< true when a PC terminal has the port open */
bool bsp_debug_wait_for_host(uint32_t timeout_ms); /**< wait up to timeout_ms for a terminal */
int  bsp_debug_read_char(void);                    /**< -1 if no character available */
void bsp_debug_write(const char *text);
void bsp_debug_printf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
void bsp_debug_flush(void);

#endif  // BSP_H
