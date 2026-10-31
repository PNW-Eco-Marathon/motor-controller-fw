/**
 * @file rtos.h
 * @brief FreeRTOS <-> Teensy 4 core glue.
 *
 * The Teensy core owns SysTick (1 kHz, drives millis()/micros()) and keeps the vector
 * table in RAM (_VectorsRam). rtos_start() hooks FreeRTOS into that:
 *   - vector[0]  = _estack           (port reads the initial MSP from VTOR[0])
 *   - vector[11] = vPortSVCHandler
 *   - vector[14] = xPortPendSVHandler (Teensy EventResponder can't be used with FreeRTOS)
 *   - vector[15] = shared SysTick: Teensy millis tick + FreeRTOS tick
 */
#ifndef RTOS_H
#define RTOS_H

/** @brief Install handlers and start the scheduler. Never returns. */
void rtos_start(void) __attribute__((noreturn));

/** @brief Fatal error: interrupts off, LED flashes fast forever (attach a debugger to inspect). */
void rtos_panic(const char *reason, const char *file, int line) __attribute__((noreturn));

#endif  // RTOS_H
