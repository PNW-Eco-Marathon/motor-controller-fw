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

#define REFERENCE_VOLTAGE_V (5)
#define CURRENT_MEAS_FILTER_ALPHA 0.05f /* low-pass: tau ~ 20 samples = 20 ms */
#define CURRENT_MEAS_SHUNT_RESISTANCE_OHMS 0.1667f /* example shunt resistance in ohms */

static current_meas_snapshot_t s_snapshot;       /* written by the task only */
static volatile bool           s_reset_minmax_request = false;
static bool                    s_adc_init_ok          = false;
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

void current_measurement_task(void *arg)
{
    (void)arg;
    current_meas_snapshot_t m            = s_snapshot; /* local working copy */
    bool                    first_sample = true;
    TickType_t              last_wake    = xTaskGetTickCount();

    for (;;)
    {
        vTaskDelayUntil(&last_wake, pdMS_TO_TICKS(CURRENT_MEAS_PERIOD_MS));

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
