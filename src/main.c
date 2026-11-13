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

#define CAPTURE_COMMAND_CHAR 'c'   /* sent by scripts/capture_current.m */
#define CAPTURE_USB_CHUNK    4096U /* bytes per USB write */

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

/* Returns true while a capture is in progress, when normal text must not be printed. */
static bool capture_service(void)
{
    int c;
    while ((c = bsp_debug_read_char()) >= 0)
    {
        if (c == CAPTURE_COMMAND_CHAR)
        {
            (void)current_measurement_capture_request();
        }
    }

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

static void print_task(void *arg)
{
    (void)arg;
    TickType_t last_wake = xTaskGetTickCount();

    for (;;)
    {
        if (capture_service())
        {
            vTaskDelay(pdMS_TO_TICKS(10U));
            last_wake = xTaskGetTickCount();
            continue;
        }

        current_meas_snapshot_t cm;
        motor_snapshot_t        mc;
        current_measurement_get_snapshot(&cm);
        motor_control_get_snapshot(&mc);
        bsp_debug_printf("[%10lu ms] ADC : A0 Raw: %4u  Volts: %.3f V (filt %.3f V) %s Current : %.3f mA\r\n",
                         (unsigned long)bsp_millis(),
                         (unsigned)cm.raw,
                         (double)cm.volts,
                         (double)cm.volts_filt,
                         cm.adc_ok ? "" : "ADC ERROR",
                         (double)cm.milliamps);
        bsp_debug_printf("               MOTOR : thr=%3u (adc %4u) hall=%u state=%u edges=%lu %s\r\n",
                         (unsigned)mc.throttle,
                         (unsigned)mc.throttle_adc10,
                         (unsigned)mc.hall,
                         (unsigned)mc.state,
                         (unsigned long)mc.hall_edges,
                         mc.halls_identified ? "" : "(halls not identified)");
        vTaskDelayUntil(&last_wake, pdMS_TO_TICKS(HELLO_PERIOD_MS));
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
