#include <stddef.h>
#include <stdint.h>
#include "FreeRTOS.h"
#include "task.h"
#include "bsp.h"
#include "rtos.h"
#include "current_measurement.h"
#include "motor_control.h"

#define LED_PERIOD_MS   500U
#define HELLO_PERIOD_MS 1000U
#define LED_STACK_WORDS   256U
#define HELLO_STACK_WORDS 512U
#define LED_PRIORITY      1U
#define HELLO_PRIORITY    2U

#define CAPTURE_COMMAND_CHAR      'c'   /* sent by scripts/sem_tool.py capture */
#define STREAM_START_COMMAND_CHAR 's'   /* start continuous binary ADC stream */
#define STREAM_STOP_COMMAND_CHAR  'x'   /* stop it, back to text status */
#define HALL_IDENTIFY_COMMAND_CHAR 'h'  /* re-identify halls (motor moves!) and save to flash */
#define CAPTURE_USB_CHUNK         4096U /* bytes per USB write */
#define ADC_CLIP_MARGIN_COUNTS    10U   /* raw this close to 0 or full scale: reading not trustworthy */
#define PRINT_POLL_MS             10U   /* command polling while idle */

/*
 * Stream packet, all little-endian, sent back to back after one
 * "SEMSTREAM,<rate_hz>,<channels>\r\n" line (channels: A0, A2, A3):
 *   u16 magic   0xA55A (bytes 5A A5)
 *   u16 count   values in this packet = frames x channels (..STREAM_PACKET_MAX_SAMPLES)
 *   u32 seq     frame number of the first frame since the stream started (time = seq / rate_hz)
 *   u16 flags   bit0: samples were lost before this packet (seq jumps)
 *   u16 sum     16-bit sum of the samples, to confirm sync
 *   u16 samples[count]  frames of interleaved 12-bit values (0..4095), each the mean of CURRENT_MEAS_STREAM_AVERAGE
 *                       raw samples, so rate_hz = CURRENT_MEAS_STREAM_OUTPUT_HZ
 */
#define STREAM_PACKET_MAGIC       0xA55AU
#define STREAM_PACKET_MAX_SAMPLES 256U
#define STREAM_PACKET_MAX_FRAMES  (STREAM_PACKET_MAX_SAMPLES / CURRENT_MEAS_STREAM_CHANNELS)
#define STREAM_FLAG_GAP           0x0001U

typedef struct /* naturally aligned: no padding, checked below */
{
    uint16_t magic;
    uint16_t count;
    uint32_t seq;
    uint16_t flags;
    uint16_t sum;
    uint16_t samples[STREAM_PACKET_MAX_SAMPLES];
} stream_packet_t;

_Static_assert(offsetof(stream_packet_t, samples) == 12U, "stream header must be 12 bytes");
/* An averaging block must span whole PWM periods, or the PWM ripple shows up as a slow beat */
_Static_assert(((CURRENT_MEAS_STREAM_AVERAGE * MOTOR_PWM_FREQ_HZ) % CURRENT_MEAS_STREAM_RATE_HZ) == 0U,
               "CURRENT_MEAS_STREAM_AVERAGE must cover a whole number of PWM periods");
_Static_assert(sizeof(stream_packet_t) == (12U + (2U * STREAM_PACKET_MAX_SAMPLES)), "stream packet has padding");

/* ---- tasks -------------------------------------------------------------------------- */
static void led_task(void *arg)
{
    (void)arg;
    TickType_t last_wake = xTaskGetTickCount();

    for (;;)
    {
        bsp_led_toggle();
        vTaskDelayUntil(&last_wake, pdMS_TO_TICKS(LED_PERIOD_MS));
    }
}

/* Text header, then count x uint16 little-endian. This task is the only USB writer while it runs. */
static void capture_send(const current_meas_capture_t *capture)
{
    bsp_debug_printf("SEMCAP,%lu,%lu,%lu,%lu\r\n",
                     (unsigned long)capture->count,
                     (unsigned long)capture->rate_hz,
                     (unsigned long)capture->elapsed_ms,
                     (unsigned long)capture->checksum);

    const uint8_t *data      = (const uint8_t *)capture->samples;
    uint32_t       remaining = capture->count * sizeof(capture->samples[0]);
    while (remaining > 0U)
    {
        const uint32_t chunk = (remaining > CAPTURE_USB_CHUNK) ? CAPTURE_USB_CHUNK : remaining;
        if (!bsp_debug_write_bytes(data, chunk))
        {
            break; /* PC stopped reading: the script reports the short transfer */
        }
        data += chunk;
        remaining -= chunk;
    }
    bsp_debug_flush();
}

static void command_poll(void)
{
    int c;
    while ((c = bsp_debug_read_char()) >= 0)
    {
        switch (c)
        {
            case CAPTURE_COMMAND_CHAR:
                (void)current_measurement_capture_request();
                break;
            case STREAM_START_COMMAND_CHAR:
                (void)current_measurement_stream_start();
                break;
            case STREAM_STOP_COMMAND_CHAR:
                current_measurement_stream_stop();
                break;
            case HALL_IDENTIFY_COMMAND_CHAR:
                if (!motor_control_request_hall_identify())
                {
                    bsp_debug_write("hall identify rejected: motor not stopped (throttle 0, wheel still)\r\n");
                }
                break;
            default:
                break;
        }
    }
}

/* Sends every new stream sample. Returns true while streaming, when normal text must not be printed. */
static bool stream_service(void)
{
    static stream_packet_t packet;
    static bool            header_sent = false;
    static bool            usb_dropped = false; /* a write failed: flag a gap on the next packet */

    switch (current_measurement_stream_state())
    {
        case CURRENT_MEAS_STREAM_OFF:
            header_sent = false;
            return false;

        case CURRENT_MEAS_STREAM_FAILED:
            bsp_debug_write("SEMSTREAM_ERR\r\n");
            bsp_debug_flush();
            current_measurement_stream_stop();
            header_sent = false;
            return true;

        case CURRENT_MEAS_STREAM_RUNNING:
            break;

        default: /* start or stop in progress */
            return true;
    }

    if (!bsp_debug_is_connected())
    {
        current_measurement_stream_stop(); /* PC closed the port: nobody to send to */
        return true;
    }
    if (!header_sent)
    {
        bsp_debug_printf("SEMSTREAM,%lu,%lu\r\n", (unsigned long)CURRENT_MEAS_STREAM_OUTPUT_HZ,
                         (unsigned long)CURRENT_MEAS_STREAM_CHANNELS);
        header_sent = true;
        usb_dropped = false;
    }

    for (;;)
    {
        uint32_t seq = 0U;
        bool     gap = false;
        const uint32_t frames = current_measurement_stream_read(packet.samples, STREAM_PACKET_MAX_FRAMES, &seq, &gap);
        if (frames == 0U)
        {
            break;
        }
        const uint32_t n = frames * CURRENT_MEAS_STREAM_CHANNELS;
        uint16_t sum = 0U;
        for (uint32_t i = 0U; i < n; i++)
        {
            sum = (uint16_t)(sum + packet.samples[i]);
        }
        packet.magic = STREAM_PACKET_MAGIC;
        packet.count = (uint16_t)n;
        packet.seq   = seq;
        packet.flags = (gap || usb_dropped) ? STREAM_FLAG_GAP : 0U;
        packet.sum   = sum;
        usb_dropped  = !bsp_debug_write_bytes(&packet, (uint32_t)(offsetof(stream_packet_t, samples) + (n * sizeof(uint16_t))));
    }
    bsp_debug_flush(); /* push out the partial USB packet now: keeps latency at ~1 ms */
    return true;
}

/* Returns true while a capture is in progress, when normal text must not be printed. */
static bool capture_service(void)
{
    switch (current_measurement_capture_state())
    {
        case CURRENT_MEAS_CAPTURE_IDLE:
            return false;
        case CURRENT_MEAS_CAPTURE_READY:
            capture_send(current_measurement_capture_result());
            current_measurement_capture_release();
            return true;
        case CURRENT_MEAS_CAPTURE_FAILED:
            bsp_debug_write("SEMCAP_ERR\r\n");
            bsp_debug_flush();
            current_measurement_capture_release();
            return true;
        default:
            return true;
    }
}

static void print_current(const char *name, float gain, uint16_t raw, float volts, float volts_filt, float milliamps,
                          bool ok)
{
    const char *status = "";
    if (!ok)
    {
        status = "ADC ERROR";
    }
    else if ((raw <= ADC_CLIP_MARGIN_COUNTS) || (raw >= (HAL_ADC_MAX_RAW - ADC_CLIP_MARGIN_COUNTS)))
    {
        status = "CLIPPED";
    }
    bsp_debug_printf("[%10lu ms] ADC : %s (x%3.0f) Raw: %4u  Volts: %.3f V (filt %.3f V) %s Current : %.3f mA\r\n",
                     (unsigned long)bsp_millis(), name, (double)gain, (unsigned)raw, (double)volts,
                     (double)volts_filt, status, (double)milliamps);
}

static void print_task(void *arg)
{
    (void)arg;
    TickType_t last_print = xTaskGetTickCount();

    for (;;)
    {
        command_poll();

        if (stream_service())
        {
            vTaskDelay(pdMS_TO_TICKS(1U)); /* ~4 averaged frames per packet at 4 kHz */
            last_print = xTaskGetTickCount();
            continue;
        }
        if (capture_service())
        {
            vTaskDelay(pdMS_TO_TICKS(PRINT_POLL_MS));
            last_print = xTaskGetTickCount();
            continue;
        }
        if ((xTaskGetTickCount() - last_print) < pdMS_TO_TICKS(HELLO_PERIOD_MS))
        {
            vTaskDelay(pdMS_TO_TICKS(PRINT_POLL_MS)); /* commands are answered within 10 ms */
            continue;
        }
        last_print = xTaskGetTickCount();

        current_meas_snapshot_t cm;
        motor_snapshot_t        mc;
        current_measurement_get_snapshot(&cm);
        motor_control_get_snapshot(&mc);
        print_current("A0", cm.gain, cm.raw, cm.volts, cm.volts_filt, cm.milliamps, cm.adc_ok);
        for (uint32_t i = 0U; i < CURRENT_MEAS_EXTRA_COUNT; i++)
        {
            const current_meas_extra_t *e = &cm.extra[i];
            print_current(e->name, e->gain, e->raw, e->volts, e->volts_filt, e->milliamps, e->valid);
        }
        const char *table = !mc.halls_identified ? "NONE (motor off, 'h' to identify)"
                            : mc.halls_from_flash ? "flash"
                                                  : "identified";
        const char *status = mc.stalled        ? " STALLED - outputs off, release throttle to re-arm"
                             : mc.wait_release ? " (release throttle to arm)"
                                               : "";
        bsp_debug_printf("               MOTOR : thr=%3u (adc %4u) hall=%u state=%u edges=%lu stalls=%lu table=%s%s\r\n",
                         (unsigned)mc.throttle,
                         (unsigned)mc.throttle_adc10,
                         (unsigned)mc.hall,
                         (unsigned)mc.state,
                         (unsigned long)mc.hall_edges,
                         (unsigned long)mc.stall_count,
                         table,
                         status);
    }
}

/* ---- init --------------------------------------------------------------------------- */
static void create_task(TaskFunction_t fn, const char *name, uint32_t stack_words, UBaseType_t prio)
{
    if (xTaskCreate(fn, name, (configSTACK_DEPTH_TYPE)stack_words, NULL, prio, NULL) != pdPASS)
    {
        rtos_panic("task create failed", name, 0);
    }
}

int main(void)
{
    bsp_init();
    (void)motor_control_init(); /* gate pins OFF as early as possible */
    (void)current_measurement_init(); /* failure is reported as "ADC ERROR" by hello_task */

    create_task(led_task, "led", LED_STACK_WORDS, LED_PRIORITY);
    create_task(print_task, "print", HELLO_STACK_WORDS, HELLO_PRIORITY);
    create_task(current_measurement_task, "current_meas", CURRENT_MEAS_STACK_WORDS, CURRENT_MEAS_PRIORITY);
    create_task(motor_control_task, "motor", MOTOR_CONTROL_STACK_WORDS, MOTOR_CONTROL_PRIORITY);
    rtos_start(); /* never returns */
}
