/**
 * @file motor_control.c
 * @brief Six-step hall BLDC control (port of SEM_edited.ino), interrupt-driven commutation.
 */
#include "motor_control.h"

#include <string.h>

#include "FreeRTOS.h"
#include "task.h"

#include "bsp.h"
#include "hal_adc.h"

/* ---- shared between ISR and task ---------------------------------------------------- */
static volatile uint8_t  s_duty       = 0U;    /* current throttle duty 0..255 */
static volatile bool     s_running    = false; /* false during identification: ISR does nothing */
static volatile uint8_t  s_last_hall  = 0U;
static volatile uint8_t  s_last_state = MOTOR_STATE_INVALID;
static volatile uint32_t s_hall_edges = 0U;
static uint8_t s_hall_to_motor[8] = {255U, 255U, 255U, 255U, 255U, 255U, 255U, 255U};

/* ---- snapshot for other tasks -------------------------------------------------------- */
static motor_snapshot_t s_snapshot;
static bool             s_adc_ok = false;

/* -------------------------------------------------------------------------------------- */
/* Helper to actually write values to transistors. High sides 0..255 PWM, low sides 0/1.   */
static void write_phases(uint8_t ah, uint8_t bh, uint8_t ch, uint8_t al, uint8_t bl, uint8_t cl)
{
    bsp_gate_write(ah, bh, ch, al != 0U, bl != 0U, cl != 0U);
}

/* motorState (0..5) -> which transistors are on. dutyCycle 0..255.
 * dutyCycle 0 or an invalid state turns all transistors off. */
static void write_pwm(uint8_t motor_state, uint8_t duty_cycle)
{
    if (duty_cycle == 0U) /* If zero throttle, turn all off */
    {
        motor_state = MOTOR_STATE_INVALID;
    }

    switch (motor_state)
    {
        case 0U: /* LOW A, HIGH B */
            write_phases(0U, duty_cycle, 0U, 1U, 0U, 0U);
            break;
        case 1U: /* LOW A, HIGH C */
            write_phases(0U, 0U, duty_cycle, 1U, 0U, 0U);
            break;
        case 2U: /* LOW B, HIGH C */
            write_phases(0U, 0U, duty_cycle, 0U, 1U, 0U);
            break;
        case 3U: /* LOW B, HIGH A */
            write_phases(duty_cycle, 0U, 0U, 0U, 1U, 0U);
            break;
        case 4U: /* LOW C, HIGH A */
            write_phases(duty_cycle, 0U, 0U, 0U, 0U, 1U);
            break;
        case 5U: /* LOW C, HIGH B */
            write_phases(0U, duty_cycle, 0U, 0U, 0U, 1U);
            break;
        default: /* All off */
            write_phases(0U, 0U, 0U, 0U, 0U, 0U);
            break;
    }
}

/* Read hall sensors WITH oversampling (majority vote) to reject noise.
 * Returns 0..7 (1..6 in normal operation): bit0 = hall 1, bit1 = hall 2, bit2 = hall 3. */
static uint8_t get_halls(void)
{
    uint8_t hall_counts[3] = {0U, 0U, 0U};
    for (uint8_t i = 0U; i < MOTOR_HALL_OVERSAMPLE; i++)
    {
        const uint8_t raw = bsp_hall_read_raw();
        hall_counts[0] += (uint8_t)(raw & 0x1U);
        hall_counts[1] += (uint8_t)((raw >> 1) & 0x1U);
        hall_counts[2] += (uint8_t)((raw >> 2) & 0x1U);
    }

    uint8_t hall = 0U;
    if (hall_counts[0] >= (MOTOR_HALL_OVERSAMPLE / 2U))
    {
        hall |= (1U << 0);
    }
    if (hall_counts[1] >= (MOTOR_HALL_OVERSAMPLE / 2U))
    {
        hall |= (1U << 1);
    }
    if (hall_counts[2] >= (MOTOR_HALL_OVERSAMPLE / 2U))
    {
        hall |= (1U << 2);
    }
    return (uint8_t)(hall & 0x7U);
}

/* Throttle from the ADC, scaled THROTTLE_LOW..THROTTLE_HIGH -> 0..255.
 * The sketch used Arduino analogRead() (10-bit); our ADC is 12-bit, so >> 2 keeps the same
 * THROTTLE_LOW/HIGH numbers. On ADC error the throttle reads 0 (motor off). */
static uint8_t read_throttle(uint16_t *adc10_out)
{
    uint16_t raw12 = 0U;
    if (hal_adc_read(&BSP_ADC_INPUT_THROTTLE, &raw12) != HAL_ADC_OK)
    {
        s_adc_ok   = false;
        *adc10_out = 0U;
        return 0U;
    }
    s_adc_ok = true;

    int32_t adc = (int32_t)(raw12 >> 2); /* 12-bit -> 10-bit */
    *adc10_out  = (uint16_t)adc;
    adc         = (adc - MOTOR_THROTTLE_LOW) * 256;
    adc         = adc / (MOTOR_THROTTLE_HIGH - MOTOR_THROTTLE_LOW);

    if (adc > 255) /* Bound the output between 0 and 255 */
    {
        return 255U;
    }
    if (adc < 0)
    {
        return 0U;
    }
    return (uint8_t)adc;
}

/* One commutation step: hall -> motor state -> transistors. Called from the hall ISR and
 * (inside a critical section) from the task, so it never runs twice at the same time. */
static void commutate(void)
{
    const uint8_t hall  = get_halls();
    const uint8_t state = s_hall_to_motor[hall];
    write_pwm(state, s_duty);
    s_last_hall  = hall;
    s_last_state = (s_duty == 0U) ? MOTOR_STATE_INVALID : state;
}

/* Hall pin CHANGE interrupt: commutate immediately (no RTOS calls in here). */
static void hall_isr(void)
{
    s_hall_edges++;
    if (s_running)
    {
        commutate();
    }
}

/* Hall auto-identification: moves the motor to all 6 states and reads the hall value of each.
 * To get a clean reading we commutate to HALF states (e.g. 3.5 by switching 3 <-> 4 every 1 ms)
 * for 400 ms, then read the halls. +2 = 90 degrees ahead, since we sit at half states. */
static void identify_halls(void)
{
    TickType_t last_wake = xTaskGetTickCount();

    for (uint8_t i = 0U; i < 6U; i++)
    {
        const uint8_t next_state = (uint8_t)((i + 1U) % 6U);
        // bsp_debug_printf("Going to %u\r\n", (unsigned)i);
        for (uint16_t j = 0U; j < MOTOR_IDENTIFY_CYCLES; j++)
        {
            vTaskDelayUntil(&last_wake, pdMS_TO_TICKS(1U));
            write_pwm(i, MOTOR_IDENTIFY_DUTY);
            vTaskDelayUntil(&last_wake, pdMS_TO_TICKS(1U));
            write_pwm(next_state, MOTOR_IDENTIFY_DUTY);
        }
        s_hall_to_motor[get_halls()] = (uint8_t)((i + 2U) % 6U);
    }

    write_pwm(0U, 0U); /* Turn phases off */

    // bsp_debug_write("hallToMotor: ");
    // for (uint8_t i = 0U; i < 8U; i++)
    // {
    //     bsp_debug_printf("%u, ", (unsigned)s_hall_to_motor[i]);
    // }
    // bsp_debug_write("\r\n");
}

static bool hall_table_complete(void)
{
    uint8_t found = 0U;
    for (uint8_t i = 0U; i < 8U; i++)
    {
        if (s_hall_to_motor[i] < 6U)
        {
            found++;
        }
    }
    return found == 6U;
}

/* ---- public ------------------------------------------------------------------------- */
bool motor_control_init(void)
{
    const hal_adc_config_t adc_config = {.hw_average = HAL_ADC_AVERAGE_4};

    bsp_gate_init(MOTOR_PWM_FREQ_HZ); /* gate pins OFF first */
    bsp_hall_init(hall_isr);          /* ISR is inert until s_running = true */

    memset(&s_snapshot, 0, sizeof(s_snapshot));
    s_snapshot.state = MOTOR_STATE_INVALID;

    s_adc_ok = (hal_adc_init(BSP_ADC_INPUT_THROTTLE.adc, &adc_config) == HAL_ADC_OK) &&
               (hal_adc_input_init(&BSP_ADC_INPUT_THROTTLE) == HAL_ADC_OK);
    s_snapshot.adc_ok = s_adc_ok;
    return s_adc_ok;
}

void motor_control_task(void *arg)
{
    (void)arg;

    identify_halls(); /* motor moves briefly (duty 20/255) */

    const bool identified = hall_table_complete();
    if (!identified)
    {
        bsp_debug_write("hall identification incomplete - motor stays OFF until reset\r\n");
    }

    __asm volatile("dmb" ::: "memory"); /* hall table fully written before the ISR may use it */
    s_running            = identified;
    TickType_t last_wake = xTaskGetTickCount();

    for (;;)
    {
        vTaskDelayUntil(&last_wake, pdMS_TO_TICKS(MOTOR_CONTROL_PERIOD_MS));

        uint16_t      adc10    = 0U;
        const uint8_t throttle = read_throttle(&adc10);

        /* new duty + refresh; masked against the hall ISR so the outputs are never half-written */
        taskENTER_CRITICAL();
        s_duty = s_running ? throttle : 0U;
        if (s_running)
        {
            commutate();
        }
        else
        {
            write_pwm(0U, 0U);
        }
        taskEXIT_CRITICAL();

        motor_snapshot_t snap;
        snap.throttle         = throttle;
        snap.throttle_adc10   = adc10;
        snap.hall             = s_last_hall;
        snap.state            = s_last_state;
        snap.halls_identified = identified;
        memcpy(snap.hall_to_motor, s_hall_to_motor, sizeof(snap.hall_to_motor));
        snap.hall_edges = s_hall_edges;
        snap.adc_ok     = s_adc_ok;

        taskENTER_CRITICAL();
        s_snapshot = snap;
        taskEXIT_CRITICAL();
    }
}

void motor_control_get_snapshot(motor_snapshot_t *out)
{
    if (out == NULL)
    {
        return;
    }
    taskENTER_CRITICAL();
    *out = s_snapshot;
    taskEXIT_CRITICAL();
}
