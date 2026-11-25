/**
 * @file current_measurement.h
 * @brief Current measurement task: samples A0, A2, A3 (pins 14, 16, 17) at 1 kHz on ADC1.
 *
 * Usage from main():
 *     current_measurement_init();
 *     create_task(current_measurement_task, "current_meas",
 *                 CURRENT_MEAS_STACK_WORDS, CURRENT_MEAS_PRIORITY);
 *
 * Pin range is 0..3.3 V (ADC reference). Current = (V - 1.65 V) / (gain * R_shunt),
 * see CURRENT_MEAS_* in current_measurement.c.
 *
 * The three inputs are converted one after the other, not simultaneously. A stream
 * records all three; a capture records A0 only, and A2 and A3 are not updated while it runs.
 *
 * The task is the only owner of ADC1 software conversions. Other tasks read a copy via
 * current_measurement_get_snapshot().
 *
 * Capture: on request the task records CURRENT_MEAS_CAPTURE_SAMPLES raw samples at
 * CURRENT_MEAS_CAPTURE_RATE_HZ into RAM2, using the hardware timer and DMA. The snapshot is not
 * updated during a capture (about 3 s), then 1 kHz sampling resumes.
 *
 * Stream: on request the task samples A0, A2 and A3 continuously at CURRENT_MEAS_STREAM_RATE_HZ into a ring
 * (DMA, no averaging) until stopped. One reader task pulls the samples with
 * current_measurement_stream_read(). The snapshot keeps updating from the newest stream sample.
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

/* Stream: continuous 40 kHz sampling of A0, A2, A3 into a ring (reuses the start of the capture
 * buffer). Three conversions of ~5.6 us each do not fit in an 80 kHz period.
 * 16384 frames = 409 ms of slack for the USB reader before samples are lost. */
#define CURRENT_MEAS_STREAM_CHANNELS    3U /* order: A0, A2, A3 */
#define CURRENT_MEAS_STREAM_RATE_HZ     40000U
#define CURRENT_MEAS_STREAM_RING_FRAMES 16384U
#define CURRENT_MEAS_STREAM_MAX_GAP_MS  100U /* reader slower than this: report a gap and resync */

/* Each streamed value is the rounded mean of this many raw 40 kHz samples (block average).
 * The ADC noise is white, so 10 cuts it ~3.2x (3.7 -> ~1.2 counts rms) and leaves 4 kHz.
 * 10 samples = exactly 2 PWM periods at 8 kHz: the PWM ripple averages out instead of
 * beating with the block length (checked in main.c). Set to 1 to stream every raw sample. */
#define CURRENT_MEAS_STREAM_AVERAGE   10U
#define CURRENT_MEAS_STREAM_OUTPUT_HZ (CURRENT_MEAS_STREAM_RATE_HZ / CURRENT_MEAS_STREAM_AVERAGE)

typedef enum
{
    CURRENT_MEAS_STREAM_OFF = 0,
    CURRENT_MEAS_STREAM_START_REQUESTED,
    CURRENT_MEAS_STREAM_RUNNING,
    CURRENT_MEAS_STREAM_STOP_REQUESTED,
    CURRENT_MEAS_STREAM_FAILED
} current_meas_stream_state_t;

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

#define CURRENT_MEAS_EXTRA_COUNT 2U /* A2, A3 */

/** @brief One additional current-sense amp input. */
typedef struct
{
    const char *name;       /**< "A2", "A3" */
    float       gain;       /**< amplifier gain used for milliamps, V/V */
    uint16_t    raw;        /**< last ADC reading, 0..4095 */
    float       volts;      /**< last reading in volts at the pin */
    float       volts_filt; /**< first-order low-pass of volts (~20 ms) */
    float       milliamps;  /**< last reading in milliamps through the shunt */
    bool        valid;      /**< last read OK in this mode */
} current_meas_extra_t;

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
    float    gain;      /**< A0 amplifier gain used for milliamps, V/V */
    current_meas_extra_t extra[CURRENT_MEAS_EXTRA_COUNT]; /**< A2, A3 */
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

/** @brief Ask for continuous streaming. false if a capture is busy or a stream is not OFF. */
bool current_measurement_stream_start(void);

/** @brief Stop streaming (or acknowledge CURRENT_MEAS_STREAM_FAILED). Safe to call any time. */
void current_measurement_stream_stop(void);

current_meas_stream_state_t current_measurement_stream_state(void);

/**
 * @brief Take the next unread stream frames (single reader task only).
 *        Each output is the mean of CURRENT_MEAS_STREAM_AVERAGE raw samples, at
 *        CURRENT_MEAS_STREAM_OUTPUT_HZ.
 * @param dst       receives up to max_frames x CURRENT_MEAS_STREAM_CHANNELS averaged values
 *                  (0..4095), interleaved A0, A2, A3
 * @param first_seq output frame number of the first frame, counted from the stream start
 *                  (time = first_seq / CURRENT_MEAS_STREAM_OUTPUT_HZ)
 * @param gap       true if frames were lost before the first one (reader too slow); first_seq is
 *                  then an estimate from the elapsed time
 * @return number of frames copied, 0 if none are new or the stream is not running
 */
uint32_t current_measurement_stream_read(uint16_t *dst, uint32_t max_frames, uint32_t *first_seq, bool *gap);

#endif  // CURRENT_MEASUREMENT_H
