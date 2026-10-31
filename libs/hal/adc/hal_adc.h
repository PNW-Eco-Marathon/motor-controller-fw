/**
 * @file hal_adc.h
 * @brief i.MX RT1062 ADC1/ADC2 hardware abstraction (12-bit SAR ADCs).
 *
 * Chip-level only: no pin numbers here. The BSP describes which pad/channel an input is.
 *
 * Current scope: software-triggered, polled single conversions (measurement task).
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
    HAL_ADC_ERR_TIMEOUT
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

/** @brief Raw counts -> volts at the pin. */
float hal_adc_raw_to_volts(uint16_t raw);

const char *hal_adc_status_str(hal_adc_status_t status);

#endif  // HAL_ADC_H
