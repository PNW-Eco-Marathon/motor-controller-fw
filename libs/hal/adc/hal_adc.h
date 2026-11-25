/**
 * @file hal_adc.h
 * @brief i.MX RT1062 ADC1/ADC2 hardware abstraction (12-bit SAR ADCs).
 *
 * Chip-level only: no pin numbers here. The BSP describes which pad/channel an input is.
 *
 * Current scope: software-triggered, polled single conversions (measurement task), plus
 * one-shot timer-paced captures to RAM (PIT -> XBAR -> ADC_ETC -> ADC1 -> DMA), and the same
 * trigger running three chained conversions continuously into a ring buffer (stream,
 * DMA reads the ADC_ETC result registers).
 * Planned: PWM-triggered paired sampling through XBAR + ADC_ETC for phase currents.
 *
 * Thread safety: an ADC instance has ONE conversion register (HC0). Each ADC instance must
 * be owned by a single task (or ISR). Do not call hal_adc_read() on the same instance from
 * two contexts.
 */
#ifndef HAL_ADC_H
#define HAL_ADC_H

#include <stdbool.h>
#include <stdint.h>

#define HAL_ADC_RESOLUTION_BITS 12U
#define HAL_ADC_MAX_RAW         4095U
#define HAL_ADC_VREF_V          3.3f /**< Teensy 4.0: ADC reference = 3.3 V supply */
#define HAL_ADC_CAPTURE_MAX_SAMPLES 512000U /**< limit of one hal_adc_capture_start() */
#define HAL_ADC_STREAM_MAX_FRAMES   32767U  /**< ring limit of hal_adc_stream_start() (one DMA TCD) */
#define HAL_ADC_STREAM_CHANNELS     3U      /**< inputs converted per trigger */
#define HAL_ADC_STREAM_FRAME_SLOTS  4U      /**< uint16 per frame in the ring: 3 results + 1 unused */

typedef enum
{
    HAL_ADC_1 = 0,
    HAL_ADC_2,
    HAL_ADC_COUNT
} hal_adc_instance_t;

typedef enum
{
    HAL_ADC_OK = 0,
    HAL_ADC_ERR_PARAM,
    HAL_ADC_ERR_NOT_INIT,
    HAL_ADC_ERR_CALIBRATION,
    HAL_ADC_ERR_TIMEOUT,
    HAL_ADC_ERR_CAPTURE
} hal_adc_status_t;

typedef enum
{
    HAL_ADC_AVERAGE_NONE = 0,
    HAL_ADC_AVERAGE_4,
    HAL_ADC_AVERAGE_8,
    HAL_ADC_AVERAGE_16,
    HAL_ADC_AVERAGE_32
} hal_adc_average_t;

typedef struct
{
    hal_adc_average_t hw_average; /**< hardware averaging per conversion */
} hal_adc_config_t;

/** @brief One analog input: which ADC + channel, and the pad it lives on. */
typedef struct
{
    hal_adc_instance_t adc;
    uint8_t            channel;      /**< ADC input channel (ADCx_INn) */
    volatile uint32_t *pad_ctl;      /**< IOMUXC SW_PAD_CTL register of the pin */
    const char        *name;         /**< for diagnostics */
} hal_adc_input_t;

/**
 * @brief Configure + calibrate one ADC (12-bit, async clock, high-speed mode).
 * Blocking (~ms for calibration). Call before the scheduler or from the owning task.
 */
hal_adc_status_t hal_adc_init(hal_adc_instance_t adc, const hal_adc_config_t *config);

/** @brief Prepare the pad for analog use (pull/keeper off). */
hal_adc_status_t hal_adc_input_init(const hal_adc_input_t *input);

/** @brief Software-triggered conversion, polled with a timeout (~20 us with 4x averaging). */
hal_adc_status_t hal_adc_read(const hal_adc_input_t *input, uint16_t *raw);

/**
 * @brief Start a one-shot capture: one conversion per timer period, stored in buffer by DMA.
 *
 * ADC1 only. No CPU or interrupts are used while it runs. Call hal_adc_init() first with the
 * averaging wanted (conversions must fit in one period), then poll hal_adc_capture_is_done()
 * and always finish with hal_adc_capture_stop(). hal_adc_read() must not be used on that ADC
 * in between.
 *
 * Uses PIT channel 3 and DMA channel 31; nothing else in the firmware may use them.
 *
 * @param buffer  32-byte aligned, and must not share a cache line with other data
 * @param samples number of 16-bit samples, up to HAL_ADC_CAPTURE_MAX_SAMPLES
 * @param rate_hz sample rate, derived from the 24 MHz PIT clock
 */
hal_adc_status_t hal_adc_capture_start(const hal_adc_input_t *input, uint16_t *buffer, uint32_t samples,
                                       uint32_t rate_hz);

/** @brief true once the capture has finished, or has stopped on a DMA error. */
bool hal_adc_capture_is_done(void);

/** @brief Stop the trigger and DMA and make the buffer readable. Reports any DMA error. */
hal_adc_status_t hal_adc_capture_stop(void);

/**
 * @brief Start a continuous stream: every timer period converts HAL_ADC_STREAM_CHANNELS inputs
 *        back to back, and DMA stores them as one frame in a ring buffer, forever.
 *
 * One DMA transfer moves a whole frame, so channels can never swap places. ADC1 only, uses
 * PIT3 + DMA 31, call hal_adc_init() first (all conversions must fit in one period), no
 * hal_adc_read() on ADC1 while it runs. A capture and a stream cannot run at the same time.
 * The caller tracks its own read position and must read faster than the ring fills
 * (frames / rate_hz seconds), or older frames are overwritten.
 *
 * @param inputs  HAL_ADC_STREAM_CHANNELS inputs, all on ADC1
 * @param buffer  frames x HAL_ADC_STREAM_FRAME_SLOTS values, 32-byte aligned, must not share a
 *                cache line with other data
 * @param frames  ring length, up to HAL_ADC_STREAM_MAX_FRAMES
 */
hal_adc_status_t hal_adc_stream_start(const hal_adc_input_t *const inputs[HAL_ADC_STREAM_CHANNELS], uint16_t *buffer,
                                      uint32_t frames, uint32_t rate_hz);

/** @brief Ring index (in frames) the DMA writes next. Frames before it are complete. */
uint32_t hal_adc_stream_write_index(void);

/**
 * @brief Copy count frames starting at frame index, wrapping around; handles the cache.
 * @param dst receives count x HAL_ADC_STREAM_CHANNELS values, in input order
 */
void hal_adc_stream_copy(uint16_t *dst, uint32_t index, uint32_t count);

/** @brief true if the stream DMA stopped on an error. */
bool hal_adc_stream_has_error(void);

/** @brief Stop the stream (trigger + DMA). */
hal_adc_status_t hal_adc_stream_stop(void);

/** @brief Raw counts -> volts at the pin. */
float hal_adc_raw_to_volts(uint16_t raw);

const char *hal_adc_status_str(hal_adc_status_t status);

#endif  // HAL_ADC_H
