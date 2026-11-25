/**
 * @file current_measurement.c
 * @brief Current measurement task (1 kHz): A0, A2, A3 analog inputs on ADC1.
 */
#include "current_measurement.h"

#include <string.h>

#include "FreeRTOS.h"
#include "task.h"

#include "bsp.h"
#include "hal_adc.h"

/* Zero-current output of the sense amp: mid-scale of the 3.3 V ADC range (HAL_ADC_VREF_V) */
#define CURRENT_MEAS_MIDPOINT_V (HAL_ADC_VREF_V / 2.0f)
#define CURRENT_MEAS_FILTER_ALPHA 0.05f /* low-pass: tau ~ 20 samples = 20 ms */
#define CURRENT_MEAS_SHUNT_RESISTANCE_OHMS 0.001f /* example shunt resistance in ohms */
/* Current-sense amplifier gains, V/V: must match the part wired to each pin */
#define CURRENT_MEAS_AMP_GAIN    50.0f  /* A0, pin 14 */
#define CURRENT_MEAS_AMP_GAIN_A2 20.0f  /* A2, pin 16 */
#define CURRENT_MEAS_AMP_GAIN_A3 100.0f /* A3, pin 17 */

static const struct
{
    const hal_adc_input_t *input;
    float                  gain;
} s_extra_inputs[CURRENT_MEAS_EXTRA_COUNT] = {
    {&BSP_ADC_INPUT_A2, CURRENT_MEAS_AMP_GAIN_A2},
    {&BSP_ADC_INPUT_A3, CURRENT_MEAS_AMP_GAIN_A3},
};

static current_meas_snapshot_t s_snapshot;       /* written by the task only */
static volatile bool           s_reset_minmax_request = false;
static bool                    s_adc_init_ok          = false;

/* RAM2 (cached, DMA buffer): aligned and sized to cache lines so nothing else shares them */
static uint16_t s_capture_samples[CURRENT_MEAS_CAPTURE_SAMPLES]
    __attribute__((section(".dmabuffers"), aligned(32), used));
static volatile current_meas_capture_state_t s_capture_state = CURRENT_MEAS_CAPTURE_IDLE;
static current_meas_capture_t                s_capture_result;

_Static_assert((sizeof(s_capture_samples) % 32U) == 0U, "capture buffer must fill whole cache lines");

/* Stream ring: the start of the capture buffer (a capture and a stream never run together) */
static volatile current_meas_stream_state_t s_stream_state = CURRENT_MEAS_STREAM_OFF;
static uint32_t   s_stream_last_write;  /* task only: ring position at the last check */
static uint32_t   s_stream_stall_ms;    /* task only: how long it has not moved */
static uint32_t   s_stream_read_index;  /* reader only */
static uint32_t   s_stream_seq;         /* sample number at s_stream_read_index, reader only */
static TickType_t s_stream_last_read;   /* reader only */
static bool       s_stream_gap_pending; /* reader only */

#define CURRENT_MEAS_STREAM_STALL_MS 100U /* no new frames for this long: report a failed stream */

_Static_assert(CURRENT_MEAS_STREAM_CHANNELS == HAL_ADC_STREAM_CHANNELS, "channel count must match the HAL");
_Static_assert((CURRENT_MEAS_EXTRA_COUNT + 1U) == CURRENT_MEAS_STREAM_CHANNELS, "stream is A0 plus the extras");
_Static_assert((CURRENT_MEAS_STREAM_RING_FRAMES * HAL_ADC_STREAM_FRAME_SLOTS) <= CURRENT_MEAS_CAPTURE_SAMPLES,
               "ring must fit in the capture buffer");
_Static_assert(CURRENT_MEAS_STREAM_RING_FRAMES <= HAL_ADC_STREAM_MAX_FRAMES, "ring too long for one DMA TCD");
_Static_assert(((CURRENT_MEAS_STREAM_RING_FRAMES * HAL_ADC_STREAM_FRAME_SLOTS * 2U) % 32U) == 0U,
               "ring must fill whole cache lines");
_Static_assert(((CURRENT_MEAS_STREAM_RING_FRAMES * 1000ULL) / CURRENT_MEAS_STREAM_RATE_HZ) >
                   (2U * CURRENT_MEAS_STREAM_MAX_GAP_MS),
               "ring must hold well over CURRENT_MEAS_STREAM_MAX_GAP_MS of samples");
_Static_assert((CURRENT_MEAS_STREAM_AVERAGE >= 1U) && (CURRENT_MEAS_STREAM_AVERAGE <= 64U),
               "average 1..64 raw samples (keeps the block on the stack small)");
_Static_assert((CURRENT_MEAS_STREAM_RATE_HZ % CURRENT_MEAS_STREAM_AVERAGE) == 0U,
               "output rate must be a whole number of Hz");

static const hal_adc_input_t *const s_stream_inputs[CURRENT_MEAS_STREAM_CHANNELS] = {
    &BSP_ADC_INPUT_A0,
    &BSP_ADC_INPUT_A2,
    &BSP_ADC_INPUT_A3,
};

/* Per channel: rounded mean of CURRENT_MEAS_STREAM_AVERAGE ring frames starting at index (wraps) */
static void current_meas_stream_block_mean(uint32_t index, uint16_t mean[CURRENT_MEAS_STREAM_CHANNELS])
{
    uint16_t block[CURRENT_MEAS_STREAM_AVERAGE * CURRENT_MEAS_STREAM_CHANNELS];
    hal_adc_stream_copy(block, index, CURRENT_MEAS_STREAM_AVERAGE);
    for (uint32_t ch = 0U; ch < CURRENT_MEAS_STREAM_CHANNELS; ch++)
    {
        uint32_t sum = 0U;
        for (uint32_t i = 0U; i < CURRENT_MEAS_STREAM_AVERAGE; i++)
        {
            sum += block[(i * CURRENT_MEAS_STREAM_CHANNELS) + ch];
        }
        mean[ch] = (uint16_t)((sum + (CURRENT_MEAS_STREAM_AVERAGE / 2U)) / CURRENT_MEAS_STREAM_AVERAGE);
    }
}
static float current_meas_raw_to_milliamps(uint16_t raw, float gain);

static void current_meas_reset_minmax(current_meas_snapshot_t *m)
{
    m->raw_min = UINT16_MAX;
    m->raw_max = 0U;
}

static void current_meas_update(current_meas_snapshot_t *m, uint16_t raw, bool first_sample)
{
    m->raw        = raw;
    m->volts      = hal_adc_raw_to_volts(raw);
    m->milliamps  = current_meas_raw_to_milliamps(raw, CURRENT_MEAS_AMP_GAIN);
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

static float current_meas_raw_to_milliamps(uint16_t raw, float gain)
{
    float volts = hal_adc_raw_to_volts(raw);
    float volts_half = volts - CURRENT_MEAS_MIDPOINT_V;
    /* I = V_out / (gain * R_shunt) */
    float milliamps = (volts_half / (gain * CURRENT_MEAS_SHUNT_RESISTANCE_OHMS)) * 1000.0f;
    return milliamps;
}

static void current_meas_update_extra(current_meas_extra_t *e, uint16_t raw)
{
    e->raw        = raw;
    e->volts      = hal_adc_raw_to_volts(raw);
    e->milliamps  = current_meas_raw_to_milliamps(raw, e->gain);
    e->volts_filt = e->valid ? (e->volts_filt + (CURRENT_MEAS_FILTER_ALPHA * (e->volts - e->volts_filt))) : e->volts;
    e->valid      = true;
}

/* A2 and A3, one software conversion each. Only while no stream or capture owns ADC1. */
static void current_meas_read_extra(current_meas_snapshot_t *m)
{
    for (uint32_t i = 0U; i < CURRENT_MEAS_EXTRA_COUNT; i++)
    {
        uint16_t raw = 0U;
        if (s_adc_init_ok && (hal_adc_read(s_extra_inputs[i].input, &raw) == HAL_ADC_OK))
        {
            current_meas_update_extra(&m->extra[i], raw);
        }
        else
        {
            m->extra[i].valid = false;
        }
    }
}

bool current_measurement_init(void)
{
    const hal_adc_config_t adc_config = {.hw_average = HAL_ADC_AVERAGE_4};

    memset(&s_snapshot, 0, sizeof(s_snapshot));
    current_meas_reset_minmax(&s_snapshot);

    s_adc_init_ok = (hal_adc_init(BSP_ADC_INPUT_A0.adc, &adc_config) == HAL_ADC_OK) &&
                    (hal_adc_input_init(&BSP_ADC_INPUT_A0) == HAL_ADC_OK);
    s_snapshot.gain = CURRENT_MEAS_AMP_GAIN;
    for (uint32_t i = 0U; i < CURRENT_MEAS_EXTRA_COUNT; i++)
    {
        s_snapshot.extra[i].name = s_extra_inputs[i].input->name;
        s_snapshot.extra[i].gain = s_extra_inputs[i].gain;
        s_adc_init_ok = (hal_adc_input_init(s_extra_inputs[i].input) == HAL_ADC_OK) && s_adc_init_ok;
    }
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

/* Stream start/stop/error handling, in the task that owns ADC1.
 * Returns true while the stream owns ADC1 (no hal_adc_read() this period). */
static bool current_meas_stream_service(current_meas_snapshot_t *m, bool *first_sample)
{
    const hal_adc_config_t stream_config = {.hw_average = HAL_ADC_AVERAGE_NONE};
    const hal_adc_config_t normal_config = {.hw_average = HAL_ADC_AVERAGE_4};

    switch (s_stream_state)
    {
        case CURRENT_MEAS_STREAM_START_REQUESTED:
            if (s_adc_init_ok && (hal_adc_init(BSP_ADC_INPUT_A0.adc, &stream_config) == HAL_ADC_OK) &&
                (hal_adc_stream_start(s_stream_inputs, s_capture_samples, CURRENT_MEAS_STREAM_RING_FRAMES,
                                      CURRENT_MEAS_STREAM_RATE_HZ) == HAL_ADC_OK))
            {
                /* Reader state first, then RUNNING: the reader only looks at it once RUNNING */
                s_stream_last_write  = 0U;
                s_stream_stall_ms    = 0U;
                s_stream_read_index  = 0U;
                s_stream_seq         = 0U;
                s_stream_gap_pending = false;
                s_stream_last_read   = xTaskGetTickCount();
                s_stream_state       = CURRENT_MEAS_STREAM_RUNNING;
                return true; /* first samples are ready next period */
            }
            (void)hal_adc_stream_stop();
            s_adc_init_ok  = (hal_adc_init(BSP_ADC_INPUT_A0.adc, &normal_config) == HAL_ADC_OK);
            s_stream_state = CURRENT_MEAS_STREAM_FAILED;
            return false;

        case CURRENT_MEAS_STREAM_RUNNING:
            {
                const uint32_t write = hal_adc_stream_write_index();
                s_stream_stall_ms    = (write == s_stream_last_write) ? (s_stream_stall_ms + CURRENT_MEAS_PERIOD_MS) : 0U;
                s_stream_last_write  = write;
            }
            if (hal_adc_stream_has_error() || (s_stream_stall_ms >= CURRENT_MEAS_STREAM_STALL_MS))
            {
                (void)hal_adc_stream_stop();
                s_adc_init_ok  = (hal_adc_init(BSP_ADC_INPUT_A0.adc, &normal_config) == HAL_ADC_OK);
                s_stream_state = CURRENT_MEAS_STREAM_FAILED;
                return false;
            }
            {
                /* Keep the snapshot alive from the newest block, averaged like the stream */
                const uint32_t oldest = (s_stream_last_write + CURRENT_MEAS_STREAM_RING_FRAMES -
                                         CURRENT_MEAS_STREAM_AVERAGE) %
                                        CURRENT_MEAS_STREAM_RING_FRAMES;
                uint16_t mean[CURRENT_MEAS_STREAM_CHANNELS];
                current_meas_stream_block_mean(oldest, mean);
                current_meas_update(m, mean[0], *first_sample);
                for (uint32_t i = 0U; i < CURRENT_MEAS_EXTRA_COUNT; i++)
                {
                    current_meas_update_extra(&m->extra[i], mean[i + 1U]);
                }
                *first_sample = false;
                m->adc_ok     = true;
            }
            return true;

        case CURRENT_MEAS_STREAM_STOP_REQUESTED:
            (void)hal_adc_stream_stop();
            /* Back to normal averaging for the 1 kHz readings (hal_adc_init also recalibrates) */
            s_adc_init_ok  = (hal_adc_init(BSP_ADC_INPUT_A0.adc, &normal_config) == HAL_ADC_OK);
            s_stream_state = CURRENT_MEAS_STREAM_OFF;
            return false;

        case CURRENT_MEAS_STREAM_OFF:
        case CURRENT_MEAS_STREAM_FAILED:
        default:
            return false;
    }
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
        const bool streaming = current_meas_stream_service(&m, &first_sample);
        if (streaming)
        {
            /* streaming: ADC1 belongs to the DMA, snapshot already updated */
        }
        else if (s_adc_init_ok && (hal_adc_read(&BSP_ADC_INPUT_A0, &raw) == HAL_ADC_OK))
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

        if (!streaming)
        {
            current_meas_read_extra(&m);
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
    bool ok = false;
    taskENTER_CRITICAL();
    if ((s_capture_state == CURRENT_MEAS_CAPTURE_IDLE) && (s_stream_state == CURRENT_MEAS_STREAM_OFF))
    {
        s_capture_state = CURRENT_MEAS_CAPTURE_REQUESTED;
        ok              = true;
    }
    taskEXIT_CRITICAL();
    return ok;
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

bool current_measurement_stream_start(void)
{
    bool ok = false;
    taskENTER_CRITICAL();
    if ((s_stream_state == CURRENT_MEAS_STREAM_OFF) && (s_capture_state == CURRENT_MEAS_CAPTURE_IDLE))
    {
        s_stream_state = CURRENT_MEAS_STREAM_START_REQUESTED;
        ok             = true;
    }
    taskEXIT_CRITICAL();
    return ok;
}

void current_measurement_stream_stop(void)
{
    taskENTER_CRITICAL();
    switch (s_stream_state)
    {
        case CURRENT_MEAS_STREAM_START_REQUESTED: /* nothing started yet */
        case CURRENT_MEAS_STREAM_FAILED:
            s_stream_state = CURRENT_MEAS_STREAM_OFF;
            break;
        case CURRENT_MEAS_STREAM_RUNNING:
            s_stream_state = CURRENT_MEAS_STREAM_STOP_REQUESTED;
            break;
        default:
            break;
    }
    taskEXIT_CRITICAL();
}

current_meas_stream_state_t current_measurement_stream_state(void)
{
    return s_stream_state;
}

uint32_t current_measurement_stream_read(uint16_t *dst, uint32_t max_frames, uint32_t *first_seq, bool *gap)
{
    if ((dst == NULL) || (first_seq == NULL) || (gap == NULL) || (max_frames == 0U))
    {
        return 0U;
    }
    *gap = false;
    if (s_stream_state != CURRENT_MEAS_STREAM_RUNNING)
    {
        return 0U;
    }

    const uint32_t   ring  = CURRENT_MEAS_STREAM_RING_FRAMES;
    const TickType_t now   = xTaskGetTickCount();
    const TickType_t since = now - s_stream_last_read;
    const uint32_t   write = hal_adc_stream_write_index();
    uint32_t         unread = (write + ring - s_stream_read_index) % ring;
    s_stream_last_read      = now;

    if (since > pdMS_TO_TICKS(CURRENT_MEAS_STREAM_MAX_GAP_MS))
    {
        /* The ring may have wrapped since the last call: drop it all and restart at the newest sample */
        const uint32_t elapsed = (uint32_t)(((uint64_t)since * portTICK_PERIOD_MS * CURRENT_MEAS_STREAM_RATE_HZ) / 1000U);
        s_stream_seq += (elapsed > unread) ? elapsed : unread;
        s_stream_read_index  = write;
        s_stream_gap_pending = true;
        return 0U;
    }

    /* Whole blocks only: a partial block stays in the ring until the next call */
    const uint32_t blocks = unread / CURRENT_MEAS_STREAM_AVERAGE;
    const uint32_t n      = (blocks < max_frames) ? blocks : max_frames;
    if (n == 0U)
    {
        return 0U;
    }
    for (uint32_t i = 0U; i < n; i++)
    {
        current_meas_stream_block_mean(s_stream_read_index, &dst[i * CURRENT_MEAS_STREAM_CHANNELS]);
        s_stream_read_index = (s_stream_read_index + CURRENT_MEAS_STREAM_AVERAGE) % ring;
    }
    /* s_stream_seq counts raw frames; output frames are numbered in blocks */
    *first_seq           = s_stream_seq / CURRENT_MEAS_STREAM_AVERAGE;
    *gap                 = s_stream_gap_pending;
    s_stream_gap_pending = false;
    s_stream_seq += n * CURRENT_MEAS_STREAM_AVERAGE;
    return n;
}
