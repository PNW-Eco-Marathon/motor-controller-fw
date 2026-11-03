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

static void print_task(void *arg)
{
    (void)arg;
    TickType_t last_wake = xTaskGetTickCount();

    for (;;)
    {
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
