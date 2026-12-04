/**
 * @file motor_control.h
 * @brief Six-step (trapezoidal) BLDC control with hall sensors - port of SEM_edited.ino.
 *
 * Same algorithm as the Arduino sketch:
 *   hall pins -> get_halls() (oversampled) -> s_hall_to_motor[] -> write_pwm(state, throttle)
 *   hall auto-identification (identify_halls), throttle 150..710 -> duty 0..255,
 *   8 kHz PWM on the high sides, low sides on/off.
 *
 * Additions:
 *   - Hall table saved in flash. Boot loads it; identification only runs when none is stored
 *     (or on request, 'h'), and only at standstill (throttle 0, wheel still).
 *   - Outputs stay off after power-up until the throttle has been seen at 0.
 *   - Stall detection (Microchip AN3453 5.2): driving with no hall edge for
 *     MOTOR_STALL_TIMEOUT_MS -> outputs off until the throttle returns to 0.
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
/* Measured with test/hall_log (46 magnet poles): 1 shaft turn = 23 electrical cycles = 138 hall
 * edges, f_electrical = rpm * MOTOR_POLE_PAIRS / 60. */
#define MOTOR_POLE_PAIRS   23U
#define MOTOR_THROTTLE_LOW  150         /* 10-bit ADC counts, as in the sketch */
#define MOTOR_THROTTLE_HIGH 710
#define MOTOR_HALL_OVERSAMPLE 4U
#define MOTOR_IDENTIFY_DUTY   20U       /* duty used while identifying halls */
#define MOTOR_IDENTIFY_CYCLES 200U      /* 200 x (1 ms + 1 ms) per state */

#define MOTOR_STATE_INVALID 255U

/* Hall table stored in flash (EEPROM emulation). Change the magic to force re-identification
 * on every board after a firmware update that changes the table meaning. */
#define MOTOR_HALL_NVM_OFFSET 0U
#define MOTOR_HALL_NVM_MAGIC  0x4C414831UL /* "1HAL" */
#define MOTOR_IDLE_MS         500U         /* standstill = throttle 0 and no hall edge this long */
/* Stall (AN3453 5.2): throttle > 0 but no hall edge this long -> outputs off until the
 * throttle returns to 0. Must be longer than the slowest hall edge spacing you drive at
 * (6 edges per electrical rev) and long enough to break away from standstill under load. */
#define MOTOR_STALL_TIMEOUT_MS 500U

typedef struct
{
    uint8_t  throttle;          /**< 0..255 duty from the throttle */
    uint16_t throttle_adc10;    /**< throttle ADC in 10-bit counts (0..1023) */
    uint8_t  hall;              /**< last hall value 0..7 (1..6 valid) */
    uint8_t  state;             /**< motor state 0..5, 255 = off/invalid */
    bool     halls_identified;  /**< valid hall table in use (else motor stays off) */
    bool     halls_from_flash;  /**< table loaded from flash at boot (false = identified this boot) */
    bool     wait_release;      /**< outputs off until the throttle is seen at 0 (after boot/re-identify) */
    uint8_t  hall_to_motor[8];  /**< hall code -> motor state, 255 = unused code */
    uint32_t hall_edges;        /**< hall interrupts since boot */
    bool     adc_ok;
    bool     stalled;           /**< stall fault latched: outputs off until throttle back to 0 */
    uint32_t stall_count;       /**< stall trips since boot */
} motor_snapshot_t;

/** @brief Gate pins OFF + PWM frequency, hall pins, throttle ADC (ADC2). Call before rtos_start(). */
bool motor_control_init(void);

/**
 * @brief Task: loads the hall table from flash, or (no valid table stored) waits for standstill,
 * identifies halls (motor moves briefly!) and saves the result. Then runs the motor from the
 * throttle once the throttle has been released to 0.
 */
void motor_control_task(void *arg);

/**
 * @brief Stop the motor, re-run hall identification (motor moves briefly!) and save the new
 * table. Use after changing motor or rewiring phases/halls. Safe from any task.
 * Only accepted at standstill (throttle 0, no hall edge for MOTOR_IDLE_MS).
 * @return false if the motor is not idle (request ignored).
 */
bool motor_control_request_hall_identify(void);

/** @brief Copy of the latest values (safe from any task). */
void motor_control_get_snapshot(motor_snapshot_t *out);

#endif  // MOTOR_CONTROL_H
