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
 *
 * Capture: on request the task records CURRENT_MEAS_CAPTURE_SAMPLES raw samples at
 * CURRENT_MEAS_CAPTURE_RATE_HZ into RAM2, using the hardware timer and DMA. The snapshot is not
 * updated during a capture (about 3 s), then 1 kHz sampling resumes.
 */
#ifndef CURRENT_MEASUREMENT_H
#define CURRENT_MEASUREMENT_H

#include <stdbool.h>
#include <stdint.h>

#define CURRENT_MEAS_STACK_WORDS 512U
#define CURRENT_MEAS_PRIORITY    3U /* above led (1) / hello (2) */
#define CURRENT_MEAS_PERIOD_MS   1U /* 1 kHz */

#define CURRENT_MEAS_CAPTURE_RATE_HZ 80000U  /* 10 samples per 8 kHz PWM cycle */
#define CURRENT_MEAS_CAPTURE_SAMPLES 240000U /* 3 s at 80 kHz, 480 KB in RAM2 */

typedef enum
{
    CURRENT_MEAS_CAPTURE_IDLE = 0,
    CURRENT_MEAS_CAPTURE_REQUESTED,
    CURRENT_MEAS_CAPTURE_RUNNING,
    CURRENT_MEAS_CAPTURE_READY,
    CURRENT_MEAS_CAPTURE_FAILED
} current_meas_capture_state_t;

typedef struct
{
    const uint16_t *samples;    /**< raw ADC values, 0..4095 */
    uint32_t        count;
    uint32_t        rate_hz;    /**< requested sample rate */
    uint32_t        elapsed_ms; /**< measured duration, to check the real rate */
    uint32_t        checksum;   /**< sum of all samples */
} current_meas_capture_t;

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

/** @brief Ask for one capture. false if one is already in progress or not yet released. */
bool current_measurement_capture_request(void);

/** @brief Where the capture is now (safe from any task). */
current_meas_capture_state_t current_measurement_capture_state(void);

/** @brief The result; only valid while the state is CURRENT_MEAS_CAPTURE_READY. */
const current_meas_capture_t *current_measurement_capture_result(void);

/** @brief Finished with the result or failure: back to CURRENT_MEAS_CAPTURE_IDLE. */
void current_measurement_capture_release(void);

#endif  // CURRENT_MEASUREMENT_H
