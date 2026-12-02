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

/* All Teensy 4.0 pins are 3.3 V max - NOT 5 V tolerant.
 * Reserved (keep free): 18/19 = I2C0 SDA/SCL (INA228), 0/1 = CAN2 RX/TX (telemetry).
 * (CAN1 would be 22/23, but those drive the gate driver on this board.) */

/* Analog inputs */
#define BSP_PIN_ANALOG_A0 14U /**< A0, pad GPIO_AD_B1_02, ADC1_IN7 / ADC2_IN7 */
#define BSP_PIN_THROTTLE  15U /**< A1, pad GPIO_AD_B1_03, ADC1_IN8 / ADC2_IN8 */
#define BSP_PIN_ANALOG_A2 16U /**< A2, pad GPIO_AD_B1_07, ADC1_IN12 / ADC2_IN12 */
#define BSP_PIN_ANALOG_A3 17U /**< A3, pad GPIO_AD_B1_06, ADC1_IN11 / ADC2_IN11 */

/** A0 analog input: sensor/current-sense amp output, 0..3.3 V. Sampled on ADC1. */
extern const hal_adc_input_t BSP_ADC_INPUT_A0;
/** A2 / A3: additional current-sense amp outputs, 0..3.3 V. Sampled on ADC1. */
extern const hal_adc_input_t BSP_ADC_INPUT_A2;
extern const hal_adc_input_t BSP_ADC_INPUT_A3;
/** Throttle (A1). Sampled on ADC2 so it never competes with the ADC1 owner. */
extern const hal_adc_input_t BSP_ADC_INPUT_THROTTLE;

/* Hall sensors (digital inputs) */
#define BSP_PIN_HALL_1 6U
#define BSP_PIN_HALL_2 7U
#define BSP_PIN_HALL_3 8U

/* Gate driver: H = high side (PWM), L = low side (on/off) */
#define BSP_PIN_GATE_AH 23U /**< FlexPWM4_1_A */
#define BSP_PIN_GATE_AL 5U  /**< wired to 20 on the PCB (pin directly opposite) */
#define BSP_PIN_GATE_BH 22U /**< FlexPWM4_0_A */
#define BSP_PIN_GATE_BL 9U
#define BSP_PIN_GATE_CH 4U  /**< FlexPWM2_0_A, wired to 21 on the PCB (pin directly opposite) */
#define BSP_PIN_GATE_CL 10U

#define BSP_GATE_PWM_MAX 255U /**< high-side duty range 0..255 (8-bit, as analogWrite) */

/* ---- Board bring-up ---------------------------------------------------------------- */
void bsp_init(void);

/* ---- Gate driver / hall sensors ---------------------------------------------------- */
/** @brief All six gate pins as outputs, high sides at pwm_freq_hz, everything OFF. */
void bsp_gate_init(uint32_t pwm_freq_hz);

/**
 * @brief Drive the six transistors. High sides: duty 0..BSP_GATE_PWM_MAX, low sides: on/off.
 * Break-before-make: everything that turns off is switched first, then what turns on.
 * Not reentrant: callers must serialise (motor_control does this).
 */
void bsp_gate_write(uint8_t ah, uint8_t bh, uint8_t ch, bool al, bool bl, bool cl);

/** @brief Hall pins as inputs; isr (may be NULL) is called on any edge of any hall pin. */
void bsp_hall_init(void (*isr)(void));

/** @brief One raw read of the three hall pins: bit0 = HALL_1, bit1 = HALL_2, bit2 = HALL_3. */
uint8_t bsp_hall_read_raw(void);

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

/* ---- Non-volatile storage (Teensy flash-emulated EEPROM, 1080 bytes) --------------- */
#define BSP_NVM_SIZE 1080U

/** @brief Read len bytes at offset; erased bytes read 0xFF. false if out of range. */
bool bsp_nvm_read(uint32_t offset, void *buf, uint32_t len);

/**
 * @brief Write len bytes at offset (unchanged bytes are skipped, so rewriting is cheap).
 * Interrupts are DISABLED during each flash program/erase (up to tens of ms on a sector
 * erase): only call while the motor is off.
 */
bool bsp_nvm_write(uint32_t offset, const void *buf, uint32_t len);

/* ---- Debug console (native USB CDC, appears as a COM port) ------------------------- */
bool bsp_debug_is_connected(void);                 /**< true when a PC terminal has the port open */
bool bsp_debug_wait_for_host(uint32_t timeout_ms); /**< wait up to timeout_ms for a terminal */
int  bsp_debug_read_char(void);                    /**< -1 if no character available */
void bsp_debug_write(const char *text);
void bsp_debug_printf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
bool bsp_debug_write_bytes(const void *data, uint32_t length); /**< raw binary; false if not all sent */
void bsp_debug_flush(void);

/**
 * @brief Make the debug console safe for several tasks: lock/unlock wrap every write.
 * Installed by rtos_start() (FreeRTOS mutex). Never print from an ISR.
 */
void bsp_debug_set_lock(void (*lock)(void), void (*unlock)(void));

#endif  // BSP_H
