/**
 * @file motor_control.h
 * @brief Six-step (trapezoidal) BLDC control with hall sensors - port of SEM_edited.ino.
 *
 * Same algorithm as the Arduino sketch:
 *   hall pins -> get_halls() (oversampled) -> s_hall_to_motor[] -> write_pwm(state, throttle)
 *   hall auto-identification at startup (identify_halls), throttle 150..710 -> duty 0..255,
 *   8 kHz PWM on the high sides, low sides on/off.
 *
 * Difference to the sketch: commutation runs in the HALL-CHANGE INTERRUPT (instant, independent of
 * the RTOS), plus a 1 kHz refresh from the task (throttle update / standstill). A polling loop in a
 * task could be held off by other tasks (USB printing can block up to 120 ms).
 *
 * Usage from main():
 *     motor_control_init();
 *     create_task(motor_control_task, "motor", MOTOR_CONTROL_STACK_WORDS, MOTOR_CONTROL_PRIORITY);
 */
#ifndef MOTOR_CONTROL_H
#define MOTOR_CONTROL_H

#include <stdbool.h>
#include <stdint.h>

#define MOTOR_CONTROL_STACK_WORDS 512U
#define MOTOR_CONTROL_PRIORITY    4U    /* highest app task: above current_meas (3) */
#define MOTOR_CONTROL_PERIOD_MS   1U    /* throttle read + refresh at 1 kHz */

#define MOTOR_PWM_FREQ_HZ  8000U        /* analogWriteFrequency(..., 8000) */
#define MOTOR_THROTTLE_LOW  150         /* 10-bit ADC counts, as in the sketch */
#define MOTOR_THROTTLE_HIGH 710
#define MOTOR_HALL_OVERSAMPLE 4U
#define MOTOR_IDENTIFY_DUTY   20U       /* duty used while identifying halls */
#define MOTOR_IDENTIFY_CYCLES 200U      /* 200 x (1 ms + 1 ms) per state */

#define MOTOR_STATE_INVALID 255U

typedef struct
{
    uint8_t  throttle;          /**< 0..255 duty from the throttle */
    uint16_t throttle_adc10;    /**< throttle ADC in 10-bit counts (0..1023) */
    uint8_t  hall;              /**< last hall value 0..7 (1..6 valid) */
    uint8_t  state;             /**< motor state 0..5, 255 = off/invalid */
    bool     halls_identified;  /**< hall table complete (all 6 states found) */
    uint8_t  hall_to_motor[8];  /**< table built by identify_halls() */
    uint32_t hall_edges;        /**< hall interrupts since boot */
    bool     adc_ok;
} motor_snapshot_t;

/** @brief Gate pins OFF + PWM frequency, hall pins, throttle ADC (ADC2). Call before rtos_start(). */
bool motor_control_init(void);

/** @brief Task: identifies halls (motor moves briefly!), then runs the motor from the throttle. */
void motor_control_task(void *arg);

/** @brief Copy of the latest values (safe from any task). */
void motor_control_get_snapshot(motor_snapshot_t *out);

#endif  // MOTOR_CONTROL_H
