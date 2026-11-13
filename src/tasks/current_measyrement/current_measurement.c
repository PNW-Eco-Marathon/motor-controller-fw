/**
 * @file current_measurement.c
 * @brief Current measurement task (1 kHz): A0 analog input on ADC1.
 */
#include "current_measurement.h"

#include <string.h>

#include "FreeRTOS.h"
#include "task.h"

#include "bsp.h"
#include "hal_adc.h"

#define REFERENCE_VOLTAGE_V (3.3) /*3.3 max V that can be read by ADC ,Change needed, also need Gain*/
#define CURRENT_MEAS_FILTER_ALPHA 0.05f /* low-pass: tau ~ 20 samples = 20 ms */
#define CURRENT_MEAS_SHUNT_RESISTANCE_OHMS 0.1667f /* example shunt resistance in ohms */

static current_meas_snapshot_t s_snapshot;       /* written by the task only */
static volatile bool           s_reset_minmax_request = false;
static bool                    s_adc_init_ok          = false;

/* RAM2 (cached, DMA buffer): aligned and sized to cache lines so nothing else shares them */
static uint16_t s_capture_samples[CURRENT_MEAS_CAPTURE_SAMPLES]
    __attribute__((section(".dmabuffers"), aligned(32), used));
static volatile current_meas_capture_state_t s_capture_state = CURRENT_MEAS_CAPTURE_IDLE;
static current_meas_capture_t                s_capture_result;

_Static_assert((sizeof(s_capture_samples) % 32U) == 0U, "capture buffer must fill whole cache lines");
static float current_meas_raw_to_milliamps(uint16_t raw);

static void current_meas_reset_minmax(current_meas_snapshot_t *m)
{
    m->raw_min = UINT16_MAX;
    m->raw_max = 0U;
}

static void current_meas_update(current_meas_snapshot_t *m, uint16_t raw, bool first_sample)
{
    m->raw        = raw;
    m->volts      = hal_adc_raw_to_volts(raw);
    m->milliamps  = current_meas_raw_to_milliamps(raw);
    m->volts_filt = first_sample ? m->volts : (m->volts_filt + (CURRENT_MEAS_FILTER_ALPHA * (m->volts - m->volts_filt)));
    if (raw < m->raw_min)
    {
        m->raw_min = raw;
    }
    if (raw > m->raw_max)
    {
        m->raw_max = raw;
    }
    m->sample_count++;
}

static float current_meas_raw_to_milliamps(uint16_t raw)
{
    float volts = hal_adc_raw_to_volts(raw);
    float volts_half = volts - (REFERENCE_VOLTAGE_V / 2.0f);
    float milliamps = (volts_half / CURRENT_MEAS_SHUNT_RESISTANCE_OHMS) * 1000.0f;
    return milliamps;
}
bool current_measurement_init(void)
{
    const hal_adc_config_t adc_config = {.hw_average = HAL_ADC_AVERAGE_4};

    memset(&s_snapshot, 0, sizeof(s_snapshot));
    current_meas_reset_minmax(&s_snapshot);

    s_adc_init_ok = (hal_adc_init(BSP_ADC_INPUT_A0.adc, &adc_config) == HAL_ADC_OK) &&
                    (hal_adc_input_init(&BSP_ADC_INPUT_A0) == HAL_ADC_OK);
    s_snapshot.adc_ok = s_adc_init_ok;
    return s_adc_init_ok;
}

/* Runs in the task that owns ADC1. Uses no averaging: a conversion must fit in 12.5 us at 80 kHz. */
static void current_meas_run_capture(void)
{
    const hal_adc_config_t capture_config = {.hw_average = HAL_ADC_AVERAGE_NONE};
    const hal_adc_config_t normal_config  = {.hw_average = HAL_ADC_AVERAGE_4};
    const uint32_t         nominal_ms     = (uint32_t)((CURRENT_MEAS_CAPTURE_SAMPLES * 1000ULL) / CURRENT_MEAS_CAPTURE_RATE_HZ);
    bool                   ok             = false;

    s_capture_state = CURRENT_MEAS_CAPTURE_RUNNING;

    if (s_adc_init_ok && (hal_adc_init(BSP_ADC_INPUT_A0.adc, &capture_config) == HAL_ADC_OK))
    {
        const TickType_t start = xTaskGetTickCount();
        if (hal_adc_capture_start(&BSP_ADC_INPUT_A0, s_capture_samples, CURRENT_MEAS_CAPTURE_SAMPLES,
                                  CURRENT_MEAS_CAPTURE_RATE_HZ) == HAL_ADC_OK)
        {
            /* Twice the expected time: a slower real rate still finishes and gets reported */
            while (!hal_adc_capture_is_done() && ((xTaskGetTickCount() - start) < pdMS_TO_TICKS(nominal_ms * 2U)))
            {
                vTaskDelay(pdMS_TO_TICKS(1U));
            }
            const bool       finished = hal_adc_capture_is_done();
            const TickType_t elapsed  = xTaskGetTickCount() - start;

            ok = (hal_adc_capture_stop() == HAL_ADC_OK) && finished;
            s_capture_result.elapsed_ms = (uint32_t)(elapsed * portTICK_PERIOD_MS);
        }
    }

    /* Back to normal averaging for the 1 kHz readings (hal_adc_init also recalibrates) */
    s_adc_init_ok = (hal_adc_init(BSP_ADC_INPUT_A0.adc, &normal_config) == HAL_ADC_OK);

    if (ok)
    {
        uint32_t checksum = 0U;
        for (uint32_t i = 0U; i < CURRENT_MEAS_CAPTURE_SAMPLES; i++)
        {
            checksum += s_capture_samples[i];
        }
        s_capture_result.samples  = s_capture_samples;
        s_capture_result.count    = CURRENT_MEAS_CAPTURE_SAMPLES;
        s_capture_result.rate_hz  = CURRENT_MEAS_CAPTURE_RATE_HZ;
        s_capture_result.checksum = checksum;
    }
    s_capture_state = ok ? CURRENT_MEAS_CAPTURE_READY : CURRENT_MEAS_CAPTURE_FAILED;
}

void current_measurement_task(void *arg)
{
    (void)arg;
    current_meas_snapshot_t m            = s_snapshot; /* local working copy */
    bool                    first_sample = true;
    TickType_t              last_wake    = xTaskGetTickCount();

    for (;;)
    {
        vTaskDelayUntil(&last_wake, pdMS_TO_TICKS(CURRENT_MEAS_PERIOD_MS));

        if (s_capture_state == CURRENT_MEAS_CAPTURE_REQUESTED)
        {
            current_meas_run_capture();
            last_wake = xTaskGetTickCount(); /* do not try to catch up on the missed periods */
        }

        if (s_reset_minmax_request)
        {
            s_reset_minmax_request = false;
            current_meas_reset_minmax(&m);
        }

        uint16_t raw = 0U;
        if (s_adc_init_ok && (hal_adc_read(&BSP_ADC_INPUT_A0, &raw) == HAL_ADC_OK))
        {
            current_meas_update(&m, raw, first_sample);
            first_sample = false;
            m.adc_ok     = true;
        }
        else
        {
            m.error_count++;
            m.adc_ok = false;
        }

        /* publish: short critical section, struct copy only */
        taskENTER_CRITICAL();
        s_snapshot = m;
        taskEXIT_CRITICAL();
    }
}

void current_measurement_get_snapshot(current_meas_snapshot_t *out)
{
    if (out == NULL)
    {
        return;
    }
    taskENTER_CRITICAL();
    *out = s_snapshot;
    taskEXIT_CRITICAL();
}

void current_measurement_reset_minmax(void)
{
    s_reset_minmax_request = true;
}

bool current_measurement_capture_request(void)
{
    if (s_capture_state != CURRENT_MEAS_CAPTURE_IDLE)
    {
        return false;
    }
    s_capture_state = CURRENT_MEAS_CAPTURE_REQUESTED;
    return true;
}

current_meas_capture_state_t current_measurement_capture_state(void)
{
    return s_capture_state;
}

const current_meas_capture_t *current_measurement_capture_result(void)
{
    return &s_capture_result;
}

void current_measurement_capture_release(void)
{
    s_capture_state = CURRENT_MEAS_CAPTURE_IDLE;
}
