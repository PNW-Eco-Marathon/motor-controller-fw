/**
 * @file rtos.c
 * @brief FreeRTOS <-> Teensy 4 core glue (vectors, shared SysTick, hooks, newlib locks).
 */
#include "rtos.h"

#include <reent.h>

#include "FreeRTOS.h"
#include "task.h"
#include "semphr.h"

#include "bsp.h"
#include "core_pins.h"

/* ---- Symbols from the Teensy core / linker script ----------------------------------- */
extern void (*volatile _VectorsRam[])(void);
extern unsigned long _estack;
extern void systick_isr(void); /* Teensy: millis()/micros() bookkeeping */

/* ---- FreeRTOS port handlers (portable/GCC/ARM_CM4F/port.c) -------------------------- */
extern void vPortSVCHandler(void);
extern void xPortPendSVHandler(void);
extern void xPortSysTickHandler(void);

#define VECTOR_INDEX_INITIAL_SP 0U
#define VECTOR_INDEX_SVC        11U
#define VECTOR_INDEX_PENDSV     14U
#define VECTOR_INDEX_SYSTICK    15U

#define PANIC_BLINK_HALF_PERIOD_CYCLES (600000000UL / 20UL) /* ~10 Hz at 600 MHz */

/* Kept in RAM so a debugger (or a future crash report) can read why we stopped */
volatile const char *g_rtos_panic_reason = NULL;
volatile const char *g_rtos_panic_file   = NULL;
volatile int         g_rtos_panic_line   = 0;

static SemaphoreHandle_t s_console_mutex = NULL;

/* Console lock: only meaningful once the scheduler runs (before that there is one context) */
static void rtos_console_lock(void)
{
    if ((s_console_mutex != NULL) && (xTaskGetSchedulerState() == taskSCHEDULER_RUNNING))
    {
        (void)xSemaphoreTake(s_console_mutex, portMAX_DELAY);
    }
}

static void rtos_console_unlock(void)
{
    if ((s_console_mutex != NULL) && (xTaskGetSchedulerState() == taskSCHEDULER_RUNNING))
    {
        (void)xSemaphoreGive(s_console_mutex);
    }
}

/* -------------------------------------------------------------------------------------- */
static void rtos_systick_isr(void)
{
    systick_isr(); /* keep millis()/micros() running */
    if (xTaskGetSchedulerState() != taskSCHEDULER_NOT_STARTED)
    {
        xPortSysTickHandler();
    }
}

/**
 * The Teensy core already runs SysTick at 1 kHz from the 100 kHz reference clock, which is
 * exactly configTICK_RATE_HZ. Overriding the port's weak setup keeps that configuration
 * (re-programming it to the CPU clock would break millis()/micros()).
 */
void vPortSetupTimerInterrupt(void); /* weak in port.c */
void vPortSetupTimerInterrupt(void)
{
}

void rtos_start(void)
{
    s_console_mutex = xSemaphoreCreateMutex();
    if (s_console_mutex == NULL)
    {
        rtos_panic("console mutex", __FILE__, __LINE__);
    }
    bsp_debug_set_lock(rtos_console_lock, rtos_console_unlock);

    __disable_irq();
    _VectorsRam[VECTOR_INDEX_INITIAL_SP] = (void (*)(void))(&_estack);
    _VectorsRam[VECTOR_INDEX_SVC]        = vPortSVCHandler;
    _VectorsRam[VECTOR_INDEX_PENDSV]     = xPortPendSVHandler;
    _VectorsRam[VECTOR_INDEX_SYSTICK]    = rtos_systick_isr;
    __asm volatile("dsb\n isb" ::: "memory");
    __enable_irq();

    vTaskStartScheduler();

    /* Only reached if the idle/timer task couldn't be created (heap too small) */
    rtos_panic("scheduler start failed", __FILE__, __LINE__);
}

void rtos_panic(const char *reason, const char *file, int line)
{
    __disable_irq();
    g_rtos_panic_reason = reason;
    g_rtos_panic_file   = file;
    g_rtos_panic_line   = line;

    for (;;)
    {
        bsp_led_toggle();
        const uint32_t start = ARM_DWT_CYCCNT;
        while ((ARM_DWT_CYCCNT - start) < PANIC_BLINK_HALF_PERIOD_CYCLES)
        {
        }
    }
}

/* ---- FreeRTOS hooks ----------------------------------------------------------------- */
void rtos_assert_failed(const char *file, int line)
{
    rtos_panic("configASSERT", file, line);
}

void vApplicationStackOverflowHook(TaskHandle_t task, char *task_name);
void vApplicationStackOverflowHook(TaskHandle_t task, char *task_name)
{
    (void)task;
    rtos_panic(task_name, "stack overflow", 0);
}

void vApplicationMallocFailedHook(void);
void vApplicationMallocFailedHook(void)
{
    rtos_panic("malloc failed", __FILE__, __LINE__);
}

/* ---- newlib malloc locking (printf with %f allocates) ------------------------------- */
void __malloc_lock(struct _reent *r);
void __malloc_unlock(struct _reent *r);

void __malloc_lock(struct _reent *r)
{
    (void)r;
    if (xTaskGetSchedulerState() != taskSCHEDULER_NOT_STARTED)
    {
        vTaskSuspendAll();
    }
}

void __malloc_unlock(struct _reent *r)
{
    (void)r;
    if (xTaskGetSchedulerState() != taskSCHEDULER_NOT_STARTED)
    {
        (void)xTaskResumeAll();
    }
}
