/**
 * @file motor_control.c
 * @brief Six-step hall BLDC control (port of SEM_edited.ino), interrupt-driven commutation.
 */
#include "motor_control.h"

#include <stddef.h>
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
static volatile bool s_identify_request = false; /* set by motor_control_request_hall_identify() */
static volatile bool s_motor_idle       = false; /* throttle 0 and no hall edge for MOTOR_IDLE_MS */
static bool          s_stalled          = false; /* stall fault latched (task only, ISR sees s_duty = 0) */
static uint32_t      s_stall_count      = 0U;    /* stall trips since boot (task only) */

/* What is stored in flash (EEPROM emulation) at MOTOR_HALL_NVM_OFFSET */
typedef struct
{
    uint32_t magic;
    uint8_t  hall_to_motor[8];
    uint8_t  crc;
} hall_record_t;
_Static_assert((MOTOR_HALL_NVM_OFFSET + sizeof(hall_record_t)) <= BSP_NVM_SIZE, "hall record must fit in NVM");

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

/* Throttle really at 0: a valid ADC reading of 0, not an ADC error (which also reads 0).
 * Only this re-arms after a stall / power-up and counts as standstill. */
static bool throttle_released(uint8_t throttle)
{
    return s_adc_ok && (throttle == 0U);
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
 * for 400 ms, then read the halls. +2 = 90 degrees ahead, since we sit at half states.
 * Caller: motor at standstill, s_running = false (ISR must not touch the table). */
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
}

/* Valid table (our motor: halls 120 deg apart):
 *  - codes 000 and 111 never occur with 120 deg halls (they mean a missing/shorted sensor),
 *    so they must be unused (255)
 *  - codes 1..6 map to the 6 states 0..5, one each
 *  - neighbouring states (s, s+1) have hall codes that differ in exactly ONE bit, because the
 *    rotor moves one 60 deg sector per state and only one hall changes per sector.
 * A stuck/disconnected sensor gives 000/111 or < 6 codes; a rotor that moved during
 * identification gives a sequence that is not one-bit-per-step. Both are rejected. */
static bool hall_table_valid(const uint8_t table[8])
{
    uint8_t hall_of_state[6] = {0U, 0U, 0U, 0U, 0U, 0U};
    uint8_t used             = 0U; /* bit n set = state n used */

    if ((table[0] != 255U) || (table[7] != 255U))
    {
        return false;
    }
    for (uint8_t hall = 1U; hall < 7U; hall++)
    {
        const uint8_t state = table[hall];
        if (state == 255U)
        {
            continue;
        }
        if ((state >= 6U) || ((used & (1U << state)) != 0U))
        {
            return false;
        }
        used |= (uint8_t)(1U << state);
        hall_of_state[state] = hall;
    }
    if (used != 0x3FU)
    {
        return false;
    }

    for (uint8_t s = 0U; s < 6U; s++)
    {
        const uint8_t diff = (uint8_t)(hall_of_state[s] ^ hall_of_state[(s + 1U) % 6U]);
        if ((diff == 0U) || ((diff & (uint8_t)(diff - 1U)) != 0U)) /* not exactly one bit */
        {
            return false;
        }
    }
    return true;
}

static uint8_t hall_record_crc(const hall_record_t *rec)
{
    /* CRC-8 (poly 0x07) over magic + table */
    const uint8_t *p   = (const uint8_t *)rec;
    uint8_t        crc = 0U;
    for (uint32_t i = 0U; i < offsetof(hall_record_t, crc); i++)
    {
        crc ^= p[i];
        for (uint8_t b = 0U; b < 8U; b++)
        {
            crc = (uint8_t)(((crc & 0x80U) != 0U) ? (((uint32_t)crc << 1) ^ 0x07U) : ((uint32_t)crc << 1));
        }
    }
    return crc;
}

/* Stored table -> s_hall_to_motor. false if nothing valid stored (first boot / erased / forgotten). */
static bool hall_table_load(void)
{
    hall_record_t rec;
    if (!bsp_nvm_read(MOTOR_HALL_NVM_OFFSET, &rec, sizeof(rec)) || (rec.magic != MOTOR_HALL_NVM_MAGIC) ||
        (rec.crc != hall_record_crc(&rec)) || !hall_table_valid(rec.hall_to_motor))
    {
        return false;
    }
    memcpy(s_hall_to_motor, rec.hall_to_motor, sizeof(s_hall_to_motor));
    return true;
}

/* Motor must be off: flash writes disable interrupts. Unchanged bytes are not rewritten. */
static bool hall_table_save(void)
{
    hall_record_t rec;
    memset(&rec, 0, sizeof(rec)); /* padding bytes defined: same table -> same bytes -> no flash write */
    rec.magic = MOTOR_HALL_NVM_MAGIC;
    memcpy(rec.hall_to_motor, s_hall_to_motor, sizeof(rec.hall_to_motor));
    rec.crc = hall_record_crc(&rec);
    return bsp_nvm_write(MOTOR_HALL_NVM_OFFSET, &rec, sizeof(rec));
}

/* Invalidate the stored table so the next boot identifies again. Motor must be off. */
static void hall_table_forget(void)
{
    const uint32_t no_magic = 0U;
    (void)bsp_nvm_write(MOTOR_HALL_NVM_OFFSET + (uint32_t)offsetof(hall_record_t, magic), &no_magic,
                        sizeof(no_magic));
}

/* Block (motor off) until throttle is 0 and no hall edge for MOTOR_IDLE_MS. Identifying a
 * turning rotor gives a wrong table, and that table would be saved. */
static void wait_for_standstill(void)
{
    TickType_t last_wake   = xTaskGetTickCount();
    TickType_t quiet_since = last_wake;
    uint32_t   edges       = s_hall_edges;
    bool       told        = false;

    for (;;)
    {
        vTaskDelayUntil(&last_wake, pdMS_TO_TICKS(MOTOR_CONTROL_PERIOD_MS));
        uint16_t      adc10    = 0U;
        const uint8_t throttle = read_throttle(&adc10);
        if (!throttle_released(throttle) || (s_hall_edges != edges))
        {
            edges       = s_hall_edges;
            quiet_since = last_wake;
            if (!told)
            {
                bsp_debug_write("hall identification waits: release throttle, keep wheel still\r\n");
                told = true;
            }
        }
        else if ((last_wake - quiet_since) >= pdMS_TO_TICKS(MOTOR_IDLE_MS))
        {
            return;
        }
    }
}

/* Run identification (caller guarantees standstill, ISR inert). Saves a good table; on failure
 * the stored table is forgotten so a reboot does not silently use an old one.
 * Returns true if the table is usable. */
static bool identify_and_store(void)
{
    memset(s_hall_to_motor, 255, sizeof(s_hall_to_motor));
    identify_halls(); /* motor moves briefly (duty 20/255), ~2.4 s */

    if (!hall_table_valid(s_hall_to_motor))
    {
        hall_table_forget();
        bsp_debug_write("hall identification failed - motor stays OFF ('h' to retry)\r\n");
        return false;
    }
    if (hall_table_save())
    {
        bsp_debug_write("hall table identified and saved to flash\r\n");
    }
    else
    {
        bsp_debug_write("hall table identified, but saving to flash failed\r\n");
    }
    return true;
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

    /* Hall table: from flash if a valid one is stored, otherwise identify at standstill and save.
     * The ISR is inert (s_running = false) the whole time. */
    bool identified = hall_table_load();
    bool from_flash = identified;
    if (identified)
    {
        bsp_debug_write("hall table loaded from flash\r\n");
    }
    else
    {
        wait_for_standstill();
        identified = identify_and_store();
    }

    /* Outputs stay off until the throttle has been seen at 0: no launch at power-up with the
     * throttle held. Same rule after a stall and after re-identification. */
    bool wait_release = true;

    __asm volatile("dmb" ::: "memory"); /* hall table fully written before the ISR may use it */
    s_running = identified;

    TickType_t last_wake      = xTaskGetTickCount();
    TickType_t last_edge_tick = last_wake; /* last hall edge seen (standstill detection) */
    uint32_t   last_edges     = s_hall_edges;
    TickType_t stall_ref_tick = last_wake; /* start of the current "driving, no hall edge" window */

    for (;;)
    {
        vTaskDelayUntil(&last_wake, pdMS_TO_TICKS(MOTOR_CONTROL_PERIOD_MS));

        uint16_t      adc10    = 0U;
        const uint8_t throttle = read_throttle(&adc10); /* ADC error reads as 0 = off */

        /* Hall edges since last period (ISR counter) */
        const uint32_t edges     = s_hall_edges;
        const bool     edge_seen = (edges != last_edges);
        if (edge_seen)
        {
            last_edges     = edges;
            last_edge_tick = last_wake;
        }

        /* Standstill: throttle 0 and no hall edge for MOTOR_IDLE_MS (gate for re-identification) */
        const bool released = throttle_released(throttle);
        s_motor_idle        = released && ((last_wake - last_edge_tick) >= pdMS_TO_TICKS(MOTOR_IDLE_MS));

        /* Re-identify on request (new motor / rewired phases or halls). Only at standstill:
         * identifying a turning rotor gives a wrong table, and the flash write disables
         * interrupts. A request while the motor is not idle is dropped. */
        if (s_identify_request)
        {
            s_identify_request = false;
            if (s_motor_idle)
            {
                taskENTER_CRITICAL();
                s_running = false; /* hall ISR stops commutating */
                s_duty    = 0U;
                write_pwm(0U, 0U);
                taskEXIT_CRITICAL();

                identified = identify_and_store(); /* ~2.4 s, motor off except the identify pulses */
                from_flash = false;
                wait_release = true;
                __asm volatile("dmb" ::: "memory");
                s_running      = identified;
                last_wake      = xTaskGetTickCount(); /* no catch-up burst of missed periods */
                last_edges     = s_hall_edges;
                last_edge_tick = last_wake;
                stall_ref_tick = last_wake;
                continue; /* throttle above is stale now: re-read next period */
            }
        }

        /* Release latch: after boot, re-identification or a stall the throttle must go to 0 once */
        if (released)
        {
            wait_release = false;
            s_stalled    = false;
        }
        const bool drive = s_running && !wait_release && !s_stalled && (throttle > 0U);

        /* Stall detection (AN3453 5.2): driving but no hall edge for MOTOR_STALL_TIMEOUT_MS ->
         * all outputs off, latched until the throttle goes to 0. The window only runs while
         * driving and restarts on every edge, so pulling away from standstill gets the full time. */
        if (!drive || edge_seen)
        {
            stall_ref_tick = last_wake;
        }
        else if ((last_wake - stall_ref_tick) >= pdMS_TO_TICKS(MOTOR_STALL_TIMEOUT_MS))
        {
            s_stalled = true;
            s_stall_count++;
        }

        /* new duty + refresh; masked against the hall ISR so the outputs are never half-written */
        taskENTER_CRITICAL();
        s_duty = (drive && !s_stalled) ? throttle : 0U; /* duty 0 -> write_pwm turns all off */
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
        snap.halls_from_flash = from_flash;
        snap.wait_release     = wait_release;
        memcpy(snap.hall_to_motor, s_hall_to_motor, sizeof(snap.hall_to_motor));
        snap.hall_edges = s_hall_edges;
        snap.adc_ok     = s_adc_ok;
        snap.stalled     = s_stalled;
        snap.stall_count = s_stall_count;

        taskENTER_CRITICAL();
        s_snapshot = snap;
        taskEXIT_CRITICAL();
    }
}

bool motor_control_request_hall_identify(void)
{
    if (!s_motor_idle)
    {
        return false;
    }
    s_identify_request = true;
    return true;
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
