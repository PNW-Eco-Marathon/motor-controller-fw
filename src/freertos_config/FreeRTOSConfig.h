/**
 * @file FreeRTOSConfig.h
 * @brief FreeRTOS configuration for the SEM motor controller (Teensy 4.0, i.MX RT1062).
 *
 * Interrupt priority map (i.MX RT1062 has 4 priority bits -> 16 levels, 0 = most urgent):
 *
 *   prio 0..1  (0x00..0x10)  NEVER masked by FreeRTOS. Reserved for the motor-control
 *                            current loop / PWM fault ISRs. Must NOT call FreeRTOS APIs.
 *   prio 2..15 (0x20..0xF0)  May call ...FromISR() APIs. Teensy core defaults all IRQs to 0x80.
 *   prio 15    (0xF0)        Kernel: PendSV + SysTick.
 */
#ifndef FREERTOS_CONFIG_H
#define FREERTOS_CONFIG_H

#ifndef __ASSEMBLER__
#include <stdint.h>
extern volatile uint32_t F_CPU_ACTUAL;     /* Teensy core: current CPU clock */
extern uint32_t          micros(void);     /* Teensy core: run-time stats clock */
void rtos_assert_failed(const char *file, int line) __attribute__((noreturn));
#endif

/* ---- Scheduler ---------------------------------------------------------------------- */
#define configUSE_PREEMPTION                    1
#define configUSE_TIME_SLICING                  1
#define configUSE_PORT_OPTIMISED_TASK_SELECTION 1
#define configUSE_TICKLESS_IDLE                 0
#define configCPU_CLOCK_HZ                      (F_CPU_ACTUAL)
#define configTICK_RATE_HZ                      1000U /* = Teensy SysTick, shared (see rtos.c) */
#define configMAX_PRIORITIES                    8
#define configMINIMAL_STACK_SIZE                256U  /* words */
#define configMAX_TASK_NAME_LEN                 16
#define configTICK_TYPE_WIDTH_IN_BITS           TICK_TYPE_WIDTH_32_BITS
#define configIDLE_SHOULD_YIELD                 1
#define configUSE_TASK_NOTIFICATIONS            1
#define configTASK_NOTIFICATION_ARRAY_ENTRIES   1
#define configUSE_MUTEXES                       1
#define configUSE_RECURSIVE_MUTEXES             1
#define configUSE_COUNTING_SEMAPHORES           1
#define configQUEUE_REGISTRY_SIZE               8
#define configUSE_QUEUE_SETS                    0
#define configENABLE_BACKWARD_COMPATIBILITY     0
#define configNUM_THREAD_LOCAL_STORAGE_POINTERS 0
#define configUSE_NEWLIB_REENTRANT              1     /* printf/malloc reentrancy per task */

/* ---- Memory ------------------------------------------------------------------------- */
#define configSUPPORT_STATIC_ALLOCATION         0
#define configSUPPORT_DYNAMIC_ALLOCATION        1
#define configTOTAL_HEAP_SIZE                   ((size_t)(64U * 1024U)) /* in DTCM (.bss) */
#define configAPPLICATION_ALLOCATED_HEAP        0

/* ---- Hooks / debug ------------------------------------------------------------------ */
#define configUSE_IDLE_HOOK                     0
#define configUSE_TICK_HOOK                     0
#define configUSE_MALLOC_FAILED_HOOK            1
#define configCHECK_FOR_STACK_OVERFLOW          2
#define configCHECK_HANDLER_INSTALLATION        1
#define configUSE_TRACE_FACILITY                1
#define configUSE_STATS_FORMATTING_FUNCTIONS    1
#define configGENERATE_RUN_TIME_STATS           1
#define configRUN_TIME_COUNTER_TYPE             uint32_t
#define portCONFIGURE_TIMER_FOR_RUN_TIME_STATS()
#define portGET_RUN_TIME_COUNTER_VALUE()        micros()

/* ---- Software timers ---------------------------------------------------------------- */
#define configUSE_TIMERS                        1
#define configTIMER_TASK_PRIORITY               (configMAX_PRIORITIES - 1)
#define configTIMER_QUEUE_LENGTH                10
#define configTIMER_TASK_STACK_DEPTH            (configMINIMAL_STACK_SIZE * 2U)

/* ---- Interrupt priorities ----------------------------------------------------------- */
#define configPRIO_BITS                              4
#define configLIBRARY_LOWEST_INTERRUPT_PRIORITY      15
#define configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY 2
#define configKERNEL_INTERRUPT_PRIORITY      (configLIBRARY_LOWEST_INTERRUPT_PRIORITY << (8 - configPRIO_BITS))
#define configMAX_SYSCALL_INTERRUPT_PRIORITY (configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY << (8 - configPRIO_BITS))

/* ---- Assert ------------------------------------------------------------------------- */
#define configASSERT(x)                         \
    do                                          \
    {                                           \
        if ((x) == 0)                           \
        {                                       \
            rtos_assert_failed(__FILE__, __LINE__); \
        }                                       \
    } while (0)

/* ---- API includes ------------------------------------------------------------------- */
#define INCLUDE_vTaskPrioritySet             1
#define INCLUDE_uxTaskPriorityGet            1
#define INCLUDE_vTaskDelete                  1
#define INCLUDE_vTaskSuspend                 1
#define INCLUDE_xTaskDelayUntil              1
#define INCLUDE_vTaskDelay                   1
#define INCLUDE_xTaskGetSchedulerState       1
#define INCLUDE_xTaskGetCurrentTaskHandle    1
#define INCLUDE_uxTaskGetStackHighWaterMark  1
#define INCLUDE_xTaskGetIdleTaskHandle       1
#define INCLUDE_eTaskGetState                1
#define INCLUDE_xTimerPendFunctionCall       1

#endif /* FREERTOS_CONFIG_H */
