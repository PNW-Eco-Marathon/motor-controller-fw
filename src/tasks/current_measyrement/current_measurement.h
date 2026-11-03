/**
 * @file current_measurement.h
 * @brief Current measurement task: samples A0 (pin 14) at 1 kHz on ADC1.
 *
 * Usage from main():
 *     current_measurement_init();
 *     create_task(current_measurement_task, "current_meas",
 *                 CURRENT_MEAS_STACK_WORDS, CURRENT_MEAS_PRIORITY);
 *
 * Values are volts at the pin for now; conversion to amps is added once the current-sense
 * part number is fixed (CURRENT_MEAS_* scaling).
 *
 * The task is the only owner of ADC1 software conversions. Other tasks read a copy via
 * current_measurement_get_snapshot().
 */
#ifndef CURRENT_MEASUREMENT_H
#define CURRENT_MEASUREMENT_H

#include <stdbool.h>
#include <stdint.h>

#define CURRENT_MEAS_STACK_WORDS 512U
#define CURRENT_MEAS_PRIORITY    3U /* above led (1) / hello (2) */
#define CURRENT_MEAS_PERIOD_MS   1U /* 1 kHz */

typedef struct
{
    uint16_t raw;        /**< last ADC reading, 0..4095 */
    float    volts;      /**< last reading in volts at the pin */
    float    volts_filt; /**< first-order low-pass of volts (~20 ms) */
    uint16_t raw_min;    /**< since start / last reset */
    uint16_t raw_max;
    uint32_t sample_count;
    uint32_t error_count;
    bool     adc_ok;     /**< ADC init + last read OK */
    float    milliamps; /**< last reading in milliamps through the shunt */
} current_meas_snapshot_t;

/** @brief Configure + calibrate ADC1 and the A0 pad. Call before rtos_start(). */
bool current_measurement_init(void);

/** @brief FreeRTOS task function (pass to xTaskCreate). */
void current_measurement_task(void *arg);

/** @brief Copy the latest values (safe from any task). */
void current_measurement_get_snapshot(current_meas_snapshot_t *out);

/** @brief Restart min/max tracking. */
void current_measurement_reset_minmax(void);

#endif  // CURRENT_MEASUREMENT_H
