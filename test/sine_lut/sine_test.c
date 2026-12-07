/**
 * @file sine_test.c
 * @brief Bench test: 3-phase sinusoidal PWM from a look-up table, for the oscilloscope. NO MOTOR.
 *
 * Standalone image (no FreeRTOS, no hall sensors), built as target `sine_test`:
 *     cmake --build build --target sine_test
 *     python scripts/sem_tool.py flash --target sine_test
 *
 * What it does (AN3453 drive-signal generator, open loop):
 *   - one LUT of SINE_LUT_STEPS steps per electrical cycle (sine_lut.h, from gen_sine_lut.py),
 *     phases A/B/C read it 120 deg apart
 *   - a phase accumulator advances through the table at SINE_TEST_UPDATE_HZ, so any electrical
 *     frequency works (the app note instead steps once per hall-period/192, same idea)
 *   - duty goes out as PWM on the three HIGH-SIDE gate pins (AH 23, BH 22, CH 4)
 *   - LOW-SIDE gate pins (AL 5, BL 9, CL 10) are held LOW by default. Key 'l' arms the LOW-SIDE
 *     CLAMP (DPWM mode only): while a phase sits at 0 % duty (120 deg of every cycle in DPWM) its
 *     low side is switched fully ON, as in AN3453, so the phase is actively held at 0 V.
 *     No per-period complementary switching: on this board no low pin is the B output of its high
 *     pin's FlexPWM submodule (CL is not on a FlexPWM at all), so there is no hardware dead time.
 *     Shoot-through is prevented by break-before-make that is CONFIRMED, never just timed:
 *       low ON   only when the high side's duty 0 has been LOADED by the FlexPWM (LDOK cleared)
 *                and one PWM period + LOW_DEAD_NS has passed since that write
 *       high > 0 only when that phase's low side has been OFF for LOW_DEAD_NS
 *     and the high duty is forced to 0 for as long as the low side is on. Any delay (USB, burst
 *     catch-up) can only make the gap longer. Stop, mode change, m -> 0, 'a': low sides OFF first.
 *   - pin 2 = scope trigger: high for the first half of every electrical cycle (phase A at 0 deg)
 *
 * Throttle on pin 15 (A1, the same throttle input as the motor firmware): the Hall throttle, or a
 * bench supply / pot. NEVER above 3.3 V. Common GND with the Teensy.
 * 0.48 V -> 0 %, 2.29 V -> 100 % (THROTTLE_LOW/HIGH, same as the motor firmware); m below
 * MOD_OFF_PM = all outputs OFF. If pin 15 reads < 0.1 V at boot the outputs stay OFF (m = 0, raise
 * it with ']') until the throttle rises above 0.1 V, then the throttle owns it.
 * Default mode is DPWM (the AN3453 table): duty goes smoothly to 0 % as the throttle goes to 0.
 * 'p' cycles what it sets: AMPLITUDE -> FREQUENCY (1..POT_FREQ_MAX_HZ, amplitude from the keys)
 * -> OFF (keys only).
 * While the throttle owns a value, the matching keys are ignored.
 *
 * Looking at it on the scope:
 *   - raw pins show 40 kHz PWM; to see the sine put an RC low-pass on each probe point
 *     (e.g. 1 k + 100 nF, fc ~1.6 kHz) or use the scope's math low-pass / high-res mode
 *   - math A-B: the line-to-line voltage, a pure sine in ALL modes (the injected common mode
 *     cancels); the per-phase shapes differ (sine / SVPWM "double hump" / DPWM clamped "saddle")
 *
 * USB serial commands (any terminal, e.g. `python scripts/sem_tool.py monitor`):
 *   1 / 2 / 3   mode: sine / svpwm / dpwm
 *   + / -       electrical frequency +/- 5 Hz         } /{  +/- 50 Hz
 *   ] / [       modulation index +/- 0.05
 *   p           pot mode: off -> amplitude -> frequency -> off
 *   r           reverse phase sequence (A-C-B)
 *   s           stop (all outputs 0) / start
 *   l           low-side clamp armed / off (default off; acts in DPWM mode with the synced driver)
 *   a           PWM driver: synced centre-aligned (default) <-> plain analogWrite() (old version)
 *   w           print the FlexPWM registers (send the output if the pins stay silent)
 *   u           pin 15 test: floating / held at 0 V / driven by a throttle
 *   d           dump one cycle of A/B/C duty counts as CSV
 *   ?           status + help
 *   t<n><CR>    FAKE THROTTLE, n = 0..1000 (0.0..100.0 %): replaces pin 15 until released, so a bench
 *               with only the Teensy can be driven (scripts/fake_throttle.py is a slider for it)
 *   t<CR>       release the fake throttle: back to pin 15, outputs OFF until it reads > 0.1 V
 */
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#include "core_pins.h"
#include "imxrt.h"
#include "usb_serial.h"

#include "sine_lut.h"

/* ---- configuration --------------------------------------------------------------------- */
#define PIN_AH 23U /* FlexPWM4_1_A  (same pins as libs/bsp/teensy40/bsp.h) */
#define PIN_BH 22U /* FlexPWM4_0_A */
#define PIN_CH 4U  /* FlexPWM2_0_A */
#define PIN_AL 5U
#define PIN_BL 9U
#define PIN_CL 10U
#define PIN_SYNC 2U  /* scope trigger */
#define PIN_LED  13U
#define PIN_POT  15U /* A1 = throttle input */

#define POT_ADC_BITS      12U
#define POT_ADC_MAX       ((1U << POT_ADC_BITS) - 1U)
#define POT_READ_MS       10U   /* 100 Hz pot sampling */
#define POT_FILTER_SHIFT  3U    /* IIR: new = old + (raw - old) / 8, kills wiper noise */
/* Real Hall throttle: 600 / 2840 = MOTOR_THROTTLE_LOW/HIGH 150 / 710 (10-bit) in 12-bit counts,
 * 0.48..2.29 V. The throttle rests at ~0.48 V, so anything up to THROTTLE_LOW is 0 %.
 * (Bench supply / pot over the full range instead: 62 / 4033 = 0.05..3.25 V.) */
#define THROTTLE_LOW      600U  /* 0.48 V and below = 0 % */
#define THROTTLE_HIGH     2840U /* 2.29 V and above = 100 % */
#define MOD_OFF_PM        30U   /* m below 0.03 = all outputs OFF (throttle noise at rest) */
#define POT_PRINT_DELTA   40U   /* also print status when the raw reading moves this much */
#define POT_ABSENT_MAX    124U  /* < 0.1 V at boot = nothing on pin 15: start with keys, m = default */
#define POT_FREQ_MAX_HZ   200U
#define POT_PRINT_MS      200U  /* status at most 5x per second while turning */

#define SINE_TEST_PWM_FREQ_HZ 40000.0f /* AN3453 uses 40 kHz */
#define SINE_TEST_PWM_BITS    12U      /* duty 0..4095 (FlexPWM has ~3750 counts at 40 kHz) */
#define SINE_TEST_PWM_MAX     ((1U << SINE_TEST_PWM_BITS) - 1U)
#define SINE_TEST_UPDATE_HZ   20000U   /* duty updates per second */
#define LOW_DEAD_NS           2000U    /* break-before-make gap, far above gate driver + MOSFET turn-off */

#define FREQ_DEFAULT_HZ  50U
#define FREQ_MIN_HZ      1U
#define FREQ_MAX_HZ      1000U          /* 20 kHz / 1000 Hz = 20 updates per cycle at the top */
#define MOD_DEFAULT_PM   900U           /* modulation index in 1/1000 */
#define MOD_STEP_PM      50U
#define MOD_MAX_SINE_PM  1000U          /* sine clips above m = 1 */
#define MOD_MAX_SV_PM    1154U          /* 2/sqrt(3): linear limit of svpwm / dpwm */

typedef enum { MODE_SINE = 0, MODE_SVPWM, MODE_DPWM, MODE_COUNT } lut_mode_t;
typedef enum { POT_AMPLITUDE = 0, POT_FREQUENCY, POT_OFF, POT_MODE_COUNT } pot_mode_t;

static const char *const s_pot_names[POT_MODE_COUNT] = {"amplitude", "frequency", "off"};

static const int16_t *const s_tables[MODE_COUNT] = {SINE_LUT_SINE, SINE_LUT_SVPWM, SINE_LUT_DPWM};
static const char *const    s_names[MODE_COUNT]  = {"sine", "svpwm", "dpwm"};
static const bool           s_half_offset[MODE_COUNT] = {true, true, false};

/* ---- state (only touched from the main loop) ------------------------------------------- */
/* DPWM = the AN3453 table (Fig. 2-3 / 4-1): bottom-clamped, offset 0, so duty goes smoothly to
 * 0 % as m -> 0. sine / svpwm sit at 50 % duty for any m > 0 (fine with complementary low sides,
 * but with the low sides held off that means every high side on half the time). */
static lut_mode_t s_mode     = MODE_DPWM;
static uint32_t   s_freq_hz  = FREQ_DEFAULT_HZ;
static uint32_t   s_mod_pm   = MOD_DEFAULT_PM;
static bool       s_reverse  = false;
static bool       s_running  = true;
static uint32_t   s_phase    = 0U; /* 0..2^32 = one electrical cycle */
static uint32_t   s_phase_inc = 0U;
static pot_mode_t s_pot_mode = POT_AMPLITUDE;
static bool       s_pot_auto = false; /* OFF only because nothing was seen at boot: hand over on first twist */
static uint32_t   s_pot_filt = 0U; /* filtered pot, POT_ADC_BITS + POT_FILTER_SHIFT bits */

/* Fake throttle ('t' command): while active it stands in for the pin 15 reading */
#define FAKE_PM_MAX 1000U
static bool     s_fake_active  = false;
static uint32_t s_fake_pm      = 0U;    /* 0..FAKE_PM_MAX = 0..100 % throttle */
static bool     s_fake_parsing = false; /* 't' seen, collecting digits */
static bool     s_fake_digits  = false;
static uint32_t s_fake_acc     = 0U;

/* ---- helpers ----------------------------------------------------------------------------- */
static uint32_t pot_scale(uint32_t scale);
static void out_printf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void out_printf(const char *fmt, ...)
{
    char    buf[160];
    va_list ap;
    va_start(ap, fmt);
    const int n = vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    if (n > 0)
    {
        usb_serial_write(buf, (uint32_t)((n < (int)sizeof(buf)) ? n : (int)sizeof(buf) - 1));
    }
}

static uint32_t mod_max_pm(void)
{
    return (s_mode == MODE_SINE) ? MOD_MAX_SINE_PM : MOD_MAX_SV_PM;
}

static void update_phase_inc(void)
{
    /* inc = f / f_update * 2^32 */
    s_phase_inc = (uint32_t)(((uint64_t)s_freq_hz << 32) / SINE_TEST_UPDATE_HZ);
}

/* LUT index -> duty counts for the current mode / modulation index */
static uint32_t duty_at(uint32_t index)
{
    const int32_t g      = s_tables[s_mode][index % SINE_LUT_STEPS];
    const int32_t offset = s_half_offset[s_mode] ? (int32_t)((SINE_TEST_PWM_MAX + 1U) / 2U) : 0;
    /* duty = offset + m * g * FULL, m in 1/1000, g in Q15 */
    int32_t duty = offset + (int32_t)(((int64_t)g * (int64_t)s_mod_pm * (int64_t)(SINE_TEST_PWM_MAX + 1U)) /
                                      ((int64_t)SINE_LUT_Q15 * 1000));
    if (duty < 0)
    {
        duty = 0;
    }
    if (duty > (int32_t)SINE_TEST_PWM_MAX)
    {
        duty = (int32_t)SINE_TEST_PWM_MAX;
    }
    return (uint32_t)duty;
}

/* Phase B lags A by 120 deg, C by 240 deg (reverse swaps B and C) */
static void phase_indices(uint32_t index_a, uint32_t *ib, uint32_t *ic)
{
    const uint32_t lag120 = (index_a + (2U * SINE_LUT_STEPS / 3U)) % SINE_LUT_STEPS;
    const uint32_t lag240 = (index_a + (SINE_LUT_STEPS / 3U)) % SINE_LUT_STEPS;
    *ib = s_reverse ? lag240 : lag120;
    *ic = s_reverse ? lag120 : lag240;
}

/* ---- synchronised centre-aligned PWM ------------------------------------------------------
 * analogWrite() is not good enough here:
 *   - it is EDGE-aligned: every phase turns on at counter 0, so all high sides rise together
 *   - AH/BH are FlexPWM4 (SM1/SM0) but CH is FlexPWM2 SM0: the core starts the two modules at
 *     different times, so phase C's PWM period sits at a random offset to A/B
 * So after analogWrite() has set the pin mux, the three submodules are reprogrammed:
 *   - CENTRE-aligned (AN3453 uses centre-aligned): pulse = [ (P - d)/2 , (P + d)/2 ), symmetric
 *     around the middle of the period, phases with different duty are nested, not stacked
 *   - FlexPWM4 SM1 re-initialises from SM0's master sync -> locked to SM0 every period
 *   - FlexPWM4 SM0 and FlexPWM2 SM0 are force-reinitialised back to back; both run from the
 *     same IPG clock with the same period, so they stay in step (skew printed as "pwm sync")
 *   - all three duty registers load together at the same period boundary (LDOK) */
#define PWM_A_MOD IMXRT_FLEXPWM4
#define PWM_A_SM  1U
#define PWM_B_MOD IMXRT_FLEXPWM4
#define PWM_B_SM  0U
#define PWM_C_MOD IMXRT_FLEXPWM2
#define PWM_C_SM  0U
#define PWM_CTRL2_BASE (FLEXPWM_SMCTRL2_INDEP | FLEXPWM_SMCTRL2_WAITEN | FLEXPWM_SMCTRL2_DBGEN | FLEXPWM_SMCTRL2_FRCEN)

#define PWM_CTRL2_CORE (FLEXPWM_SMCTRL2_INDEP | FLEXPWM_SMCTRL2_WAITEN | FLEXPWM_SMCTRL2_DBGEN) /* core default */
#define PWM4_MASK      ((1U << PWM_A_SM) | (1U << PWM_B_SM))
#define PWM2_MASK      (1U << PWM_C_SM)

static uint32_t s_pwm_period = 0U;   /* counts per PWM period (IPG clock, no prescaler) */
static bool     s_pwm_sync   = true; /* true: own centre-aligned synced driver, false: analogWrite() */

/* Low-side clamp state. Times are ARM_DWT_CYCCNT (CPU clock), compared wrap-safe. */
static const uint8_t s_low_pins[3] = {PIN_AL, PIN_BL, PIN_CL};
static bool     s_low_enable     = false;   /* 'l': clamp armed (default OFF) */
static bool     s_low_on[3]      = {false, false, false};
static bool     s_low_cooling[3] = {false, false, false}; /* turned off, LOW_DEAD_NS not yet over */
static uint32_t s_low_off_cyc[3] = {0U, 0U, 0U};
static uint32_t s_written[3]     = {0U, 0U, 0U}; /* high duties of the LAST write_outputs() */
static uint32_t s_write_cyc      = 0U;           /* when that write armed LDOK */
static uint32_t s_period_cyc     = 0U;           /* one PWM period in CPU cycles */
static uint32_t s_dead_cyc       = 0U;           /* LOW_DEAD_NS in CPU cycles */

/* Wait (max 1 ms) until the previous LDOK has been taken at a period boundary, so a CLDOK
 * never collides with a pending LDOK of the same submodule. */
static void pwm_wait_loaded(void)
{
    const uint32_t start = micros();
    while ((((IMXRT_FLEXPWM4.MCTRL & FLEXPWM_MCTRL_LDOK(PWM4_MASK)) != 0U) ||
            ((IMXRT_FLEXPWM2.MCTRL & FLEXPWM_MCTRL_LDOK(PWM2_MASK)) != 0U)) &&
           ((micros() - start) < 1000U))
    {
    }
}

static void pwm_sm_set_duty(IMXRT_FLEXPWM_t *p, uint32_t sm, uint32_t duty)
{
    const uint32_t cval = (duty * s_pwm_period) / SINE_TEST_PWM_MAX; /* 0..period */
    if (cval == 0U)
    {
        p->SM[sm].VAL2 = (uint16_t)s_pwm_period; /* never set (counter max is period-1) */
        p->SM[sm].VAL3 = 0U;                     /* cleared every period: solid LOW */
        return;
    }
    const uint32_t on = (s_pwm_period - cval) / 2U;
    p->SM[sm].VAL2 = (uint16_t)on;          /* set   */
    p->SM[sm].VAL3 = (uint16_t)(on + cval); /* clear; == period at 100 %: never cleared */
}

static void pwm_sm_config(IMXRT_FLEXPWM_t *p, uint32_t sm, uint16_t ctrl2)
{
    p->SM[sm].CTRL2 = ctrl2;
    p->SM[sm].CTRL  = FLEXPWM_SMCTRL_FULL | FLEXPWM_SMCTRL_PRSC(0);
    p->SM[sm].INIT  = 0U;
    p->SM[sm].VAL0  = 0U;
    p->SM[sm].VAL1  = (uint16_t)(s_pwm_period - 1U);
    pwm_sm_set_duty(p, sm, 0U);
}

static void write_outputs(uint32_t a, uint32_t b, uint32_t c)
{
    s_written[0] = a;
    s_written[1] = b;
    s_written[2] = c;
    s_write_cyc  = ARM_DWT_CYCCNT;
    if (!s_pwm_sync)
    {
        analogWrite(PIN_AH, (int)a); /* edge-aligned, unsynchronised (the original version) */
        analogWrite(PIN_BH, (int)b);
        analogWrite(PIN_CH, (int)c);
        return;
    }
    IMXRT_FLEXPWM4.MCTRL |= FLEXPWM_MCTRL_CLDOK((1U << PWM_A_SM) | (1U << PWM_B_SM));
    IMXRT_FLEXPWM2.MCTRL |= FLEXPWM_MCTRL_CLDOK(1U << PWM_C_SM);
    pwm_sm_set_duty(&PWM_A_MOD, PWM_A_SM, a);
    pwm_sm_set_duty(&PWM_B_MOD, PWM_B_SM, b);
    pwm_sm_set_duty(&PWM_C_MOD, PWM_C_SM, c);
    IMXRT_FLEXPWM4.MCTRL |= FLEXPWM_MCTRL_LDOK((1U << PWM_A_SM) | (1U << PWM_B_SM));
    IMXRT_FLEXPWM2.MCTRL |= FLEXPWM_MCTRL_LDOK(1U << PWM_C_SM);
}

static void pwm_init(void)
{
    /* let the core set pin mux + output enable, then take the submodules over */
    static const uint8_t high_pins[] = {PIN_AH, PIN_BH, PIN_CH};
    for (uint32_t i = 0U; i < sizeof(high_pins); i++)
    {
        analogWriteFrequency(high_pins[i], SINE_TEST_PWM_FREQ_HZ);
        analogWrite(high_pins[i], 0);
    }

    analogWriteResolution(SINE_TEST_PWM_BITS); /* for the analogWrite() fallback ('a') */
    s_pwm_period = (uint32_t)((float)F_BUS_ACTUAL / SINE_TEST_PWM_FREQ_HZ + 0.5f); /* 3750 @ 150 MHz */
    s_period_cyc = (uint32_t)(((uint64_t)s_pwm_period * F_CPU_ACTUAL) / F_BUS_ACTUAL) + 1U; /* round up */
    s_dead_cyc   = (uint32_t)(((uint64_t)LOW_DEAD_NS * F_CPU_ACTUAL) / 1000000000ULL) + 1U;
    if (!s_pwm_sync)
    {
        return;
    }

    pwm_wait_loaded();
    IMXRT_FLEXPWM4.MCTRL |= FLEXPWM_MCTRL_CLDOK((1U << PWM_A_SM) | (1U << PWM_B_SM));
    IMXRT_FLEXPWM2.MCTRL |= FLEXPWM_MCTRL_CLDOK(1U << PWM_C_SM);
    pwm_sm_config(&PWM_B_MOD, PWM_B_SM, PWM_CTRL2_BASE);                               /* master  */
    pwm_sm_config(&PWM_A_MOD, PWM_A_SM, PWM_CTRL2_BASE | FLEXPWM_SMCTRL2_INIT_SEL(2)); /* SM0 sync */
    pwm_sm_config(&PWM_C_MOD, PWM_C_SM, PWM_CTRL2_BASE);
    IMXRT_FLEXPWM4.MCTRL |= FLEXPWM_MCTRL_LDOK((1U << PWM_A_SM) | (1U << PWM_B_SM));
    IMXRT_FLEXPWM2.MCTRL |= FLEXPWM_MCTRL_LDOK(1U << PWM_C_SM);

    delay(2); /* > one old period (core default ~4.5 kHz), so the new period is loaded */

    __disable_irq(); /* restart both modules' counters as close together as possible */
    PWM_B_MOD.SM[PWM_B_SM].CTRL2 |= FLEXPWM_SMCTRL2_FORCE;
    PWM_C_MOD.SM[PWM_C_SM].CTRL2 |= FLEXPWM_SMCTRL2_FORCE;
    PWM_A_MOD.SM[PWM_A_SM].CTRL2 |= FLEXPWM_SMCTRL2_FORCE;
    __enable_irq();
}

/* ---- low-side clamp ----------------------------------------------------------------------
 * Turning a low side OFF is always safe and done at once. Turning one ON, or giving a high side
 * duty again, waits for the conditions in the file header. */
static void lows_all_off(void)
{
    const uint32_t now = ARM_DWT_CYCCNT;
    for (uint32_t p = 0U; p < 3U; p++)
    {
        if (s_low_on[p])
        {
            digitalWriteFast(s_low_pins[p], LOW);
            s_low_on[p]      = false;
            s_low_cooling[p] = true;
            s_low_off_cyc[p] = now;
        }
    }
}

/* The last write has been loaded by the FlexPWM (no LDOK pending) and a full period + dead time
 * has passed since it, so whatever pulse the values before it produced has ended >= LOW_DEAD_NS ago. */
static bool pwm_write_settled(uint32_t now)
{
    const bool loaded = ((IMXRT_FLEXPWM4.MCTRL & FLEXPWM_MCTRL_LDOK(PWM4_MASK)) == 0U) &&
                        ((IMXRT_FLEXPWM2.MCTRL & FLEXPWM_MCTRL_LDOK(PWM2_MASK)) == 0U);
    return loaded && ((now - s_write_cyc) >= (s_period_cyc + s_dead_cyc));
}

/* Decide the low sides for this update and zero any high duty that is not allowed yet.
 * d[] = the duties about to be written; clamp = low sides may be used at all. */
static void lows_update(uint32_t d[3], bool clamp)
{
    const uint32_t now     = ARM_DWT_CYCCNT;
    const bool     settled = pwm_write_settled(now);
    for (uint32_t p = 0U; p < 3U; p++)
    {
        const bool want = clamp && (d[p] == 0U);
        if (s_low_on[p])
        {
            if (!want)
            {
                digitalWriteFast(s_low_pins[p], LOW); /* break first ... */
                s_low_on[p]      = false;
                s_low_cooling[p] = true;
                s_low_off_cyc[p] = now;
            }
            d[p] = 0U; /* ... high stays off this update either way */
            continue;
        }
        if (s_low_cooling[p])
        {
            if ((now - s_low_off_cyc[p]) < s_dead_cyc)
            {
                d[p] = 0U; /* ... make only after the dead time */
                continue;
            }
            s_low_cooling[p] = false;
        }
        if (want && settled && (s_written[p] == 0U))
        {
            digitalWriteFast(s_low_pins[p], HIGH); /* high side's 0 is loaded and its pulse long over */
            s_low_on[p] = true;
        }
    }
}

/* Switch between the synced centre-aligned driver and plain analogWrite() (key 'a') */
static void pwm_select(bool sync)
{
    lows_all_off(); /* the clamp only runs with the synced driver */
    write_outputs(0U, 0U, 0U);
    s_pwm_sync = sync;
    if (sync)
    {
        pwm_init();
        return;
    }
    /* back to what the core expects: no master sync, set at 0, clear at VAL3 */
    pwm_wait_loaded();
    IMXRT_FLEXPWM4.MCTRL |= FLEXPWM_MCTRL_CLDOK(PWM4_MASK);
    IMXRT_FLEXPWM2.MCTRL |= FLEXPWM_MCTRL_CLDOK(PWM2_MASK);
    PWM_A_MOD.SM[PWM_A_SM].CTRL2 = PWM_CTRL2_CORE;
    PWM_B_MOD.SM[PWM_B_SM].CTRL2 = PWM_CTRL2_CORE;
    PWM_C_MOD.SM[PWM_C_SM].CTRL2 = PWM_CTRL2_CORE;
    PWM_A_MOD.SM[PWM_A_SM].VAL2  = 0U;
    PWM_B_MOD.SM[PWM_B_SM].VAL2  = 0U;
    PWM_C_MOD.SM[PWM_C_SM].VAL2  = 0U;
    PWM_A_MOD.SM[PWM_A_SM].VAL3  = 0U;
    PWM_B_MOD.SM[PWM_B_SM].VAL3  = 0U;
    PWM_C_MOD.SM[PWM_C_SM].VAL3  = 0U;
    IMXRT_FLEXPWM4.MCTRL |= FLEXPWM_MCTRL_LDOK(PWM4_MASK);
    IMXRT_FLEXPWM2.MCTRL |= FLEXPWM_MCTRL_LDOK(PWM2_MASK);
}

/* Register dump for debugging (key 'w') */
static void pwm_dump_regs(void)
{
    static const char    names[3]  = {'A', 'B', 'C'};
    static const uint8_t pins[3]   = {PIN_AH, PIN_BH, PIN_CH};
    static const uint8_t sms[3]    = {PWM_A_SM, PWM_B_SM, PWM_C_SM};
    IMXRT_FLEXPWM_t *const mods[3] = {&PWM_A_MOD, &PWM_B_MOD, &PWM_C_MOD};

    out_printf("\r\npwm regs (driver=%s, period=%lu)  PWM4 MCTRL=%04X OUTEN=%04X  PWM2 MCTRL=%04X OUTEN=%04X\r\n",
               s_pwm_sync ? "sync" : "analogWrite", (unsigned long)s_pwm_period, (unsigned)IMXRT_FLEXPWM4.MCTRL,
               (unsigned)IMXRT_FLEXPWM4.OUTEN, (unsigned)IMXRT_FLEXPWM2.MCTRL, (unsigned)IMXRT_FLEXPWM2.OUTEN);
    for (uint32_t i = 0U; i < 3U; i++)
    {
        IMXRT_FLEXPWM_t *const p  = mods[i];
        const uint32_t         sm = sms[i];
        out_printf("  %c pin%2u mux=%08lX CTRL=%04X CTRL2=%04X INIT=%u VAL1=%u VAL2=%u VAL3=%u CNT=%u\r\n", names[i],
                   (unsigned)pins[i], (unsigned long)*(portConfigRegister(pins[i])), (unsigned)p->SM[sm].CTRL,
                   (unsigned)p->SM[sm].CTRL2, (unsigned)p->SM[sm].INIT, (unsigned)p->SM[sm].VAL1,
                   (unsigned)p->SM[sm].VAL2, (unsigned)p->SM[sm].VAL3, (unsigned)p->SM[sm].CNT);
    }
    usb_serial_flush_output();
}

/* Counter difference between phases right now, in IPG counts (6.7 ns). Includes a few counts of
 * register read time, so ~0..5 = in sync; a large or drifting number = not in sync. */
static void pwm_sync_skew(int32_t *b_minus_a, int32_t *c_minus_a)
{
    __disable_irq();
    const int32_t ca = (int32_t)PWM_A_MOD.SM[PWM_A_SM].CNT;
    const int32_t cb = (int32_t)PWM_B_MOD.SM[PWM_B_SM].CNT;
    const int32_t cc = (int32_t)PWM_C_MOD.SM[PWM_C_SM].CNT;
    __enable_irq();
    const int32_t p = (int32_t)s_pwm_period;
    *b_minus_a      = (((cb - ca) % p) + p + (p / 2)) % p - (p / 2); /* wrap to -P/2..P/2 */
    *c_minus_a      = (((cc - ca) % p) + p + (p / 2)) % p - (p / 2);
}

static void pwm_step(void)
{
    if (!s_running)
    {
        return;
    }
    s_phase += s_phase_inc;
    uint32_t d[3] = {0U, 0U, 0U};
    /* (near) zero throttle = all outputs OFF, high AND low sides (as motor_control does). Otherwise
     * sine/svpwm sit at 50 % duty on all three phases: identical centre-aligned pulses, all on together. */
    const bool active = (s_mod_pm >= MOD_OFF_PM);
    if (active)
    {
        const uint32_t ia = (uint32_t)(((uint64_t)s_phase * SINE_LUT_STEPS) >> 32);
        uint32_t       ib = 0U;
        uint32_t       ic = 0U;
        phase_indices(ia, &ib, &ic);
        d[0] = duty_at(ia);
        d[1] = duty_at(ib);
        d[2] = duty_at(ic);
    }
    lows_update(d, active && s_low_enable && s_pwm_sync && (s_mode == MODE_DPWM));
    write_outputs(d[0], d[1], d[2]);
    digitalWriteFast(PIN_SYNC, (s_phase < 0x80000000UL) ? HIGH : LOW);
}

static void print_status(void)
{
    out_printf("\r\nsine_test: mode=%s f=%lu Hz m=%lu.%03lu seq=%s %s throttle(%s)->%s %lu mV (%lu%%) | LUT %u steps, PWM %lu Hz %u-bit, update %u Hz\r\n",
               s_names[s_mode], (unsigned long)s_freq_hz, (unsigned long)(s_mod_pm / 1000U),
               (unsigned long)(s_mod_pm % 1000U), s_reverse ? "A-C-B" : "A-B-C", s_running ? "RUNNING" : "STOPPED",
               s_fake_active ? "FAKE" : "pin15", s_pot_names[s_pot_mode], (unsigned long)(((s_pot_filt >> POT_FILTER_SHIFT) * 3300U) / POT_ADC_MAX),
               (unsigned long)pot_scale(100U),
               (unsigned)SINE_LUT_STEPS, (unsigned long)SINE_TEST_PWM_FREQ_HZ, (unsigned)SINE_TEST_PWM_BITS,
               (unsigned)SINE_TEST_UPDATE_HZ);
    int32_t skew_b = 0;
    int32_t skew_c = 0;
    pwm_sync_skew(&skew_b, &skew_c);
    if (s_pwm_sync)
    {
        out_printf("  pwm: SYNC centre-aligned, period %lu counts, sync B-A=%ld C-A=%ld counts (0..5 = in sync)\r\n",
                   (unsigned long)s_pwm_period, (long)skew_b, (long)skew_c);
    }
    else
    {
        out_printf("  pwm: analogWrite() edge-aligned, NOT synchronised (press 'a' for sync)\r\n");
    }
    const bool clamp_live = s_low_enable && s_pwm_sync && (s_mode == MODE_DPWM);
    out_printf("  low sides: %s  (on now: A=%u B=%u C=%u)\r\n",
               !s_low_enable ? "OFF (press 'l' to arm the DPWM clamp)"
               : clamp_live  ? "CLAMP ARMED: a low side is ON while its phase is at 0 % duty"
                             : "armed but inactive: needs DPWM mode (3) and the sync driver",
               (unsigned)s_low_on[0], (unsigned)s_low_on[1], (unsigned)s_low_on[2]);
    out_printf("  1/2/3 mode  +/- 5Hz  }/{ 50Hz  ]/[ m+-0.05  p throttle mode  r reverse  s stop/start  l low sides  a pwm driver  w regs  u pin15 test  d dump  ? help\r\n");
    usb_serial_flush_output();
}

static void dump_lut(void)
{
    out_printf("index,deg,a,b,c\r\n");
    for (uint32_t i = 0U; i < SINE_LUT_STEPS; i++)
    {
        uint32_t ib = 0U;
        uint32_t ic = 0U;
        phase_indices(i, &ib, &ic);
        out_printf("%lu,%lu.%02lu,%lu,%lu,%lu\r\n", (unsigned long)i, (unsigned long)((i * 360U) / SINE_LUT_STEPS),
                   (unsigned long)(((i * 36000U) / SINE_LUT_STEPS) % 100U), (unsigned long)duty_at(i),
                   (unsigned long)duty_at(ib), (unsigned long)duty_at(ic));
    }
    usb_serial_flush_output();
}

/* Throttle THROTTLE_LOW..THROTTLE_HIGH -> 0..scale, clamped */
static uint32_t pot_scale(uint32_t scale)
{
    const uint32_t raw = s_pot_filt >> POT_FILTER_SHIFT;
    if (raw <= THROTTLE_LOW)
    {
        return 0U;
    }
    if (raw >= THROTTLE_HIGH)
    {
        return scale;
    }
    return ((raw - THROTTLE_LOW) * scale) / (THROTTLE_HIGH - THROTTLE_LOW);
}

/* Read + filter the pot, apply it. Returns true when the applied value changed. */
/* Key 'u': is anything connected to pin 15? Read it plain, then with the internal pull-up
 * (~22..100 k to 3.3 V) and pull-down. Floating pin: follows the pull (~3300 / ~0 mV).
 * Driven by a throttle / pot: barely moves. Shorted to GND: stays 0 with the pull-up too. */
static void throttle_pin_test(void)
{
    const uint32_t plain = (uint32_t)analogRead(PIN_POT);
    pinMode(PIN_POT, INPUT_PULLUP);
    delay(5);
    const uint32_t up = (uint32_t)analogRead(PIN_POT);
    pinMode(PIN_POT, INPUT_PULLDOWN);
    delay(5);
    const uint32_t down = (uint32_t)analogRead(PIN_POT);
    pinMode(PIN_POT, INPUT_DISABLE); /* back to analog, no pulls */
    delay(5);

    const uint32_t mv_plain = (plain * 3300U) / POT_ADC_MAX;
    const uint32_t mv_up    = (up * 3300U) / POT_ADC_MAX;
    const uint32_t mv_down  = (down * 3300U) / POT_ADC_MAX;
    out_printf("\r\npin 15 test: plain %lu mV, pull-up %lu mV, pull-down %lu mV -> ", (unsigned long)mv_plain,
               (unsigned long)mv_up, (unsigned long)mv_down);
    if ((mv_up > 2500U) && (mv_down < 300U))
    {
        out_printf("FLOATING: nothing is connected to pin 15 (check the throttle signal wire)\r\n");
    }
    else if (mv_up < 300U)
    {
        out_printf("held at 0 V by something strong: throttle output at 0 V (unpowered?) or shorted to GND\r\n");
    }
    else
    {
        out_printf("DRIVEN at ~%lu mV: a signal is connected, twist the throttle and watch the status\r\n",
                   (unsigned long)mv_plain);
    }
    usb_serial_flush_output();
}

static bool pot_service(void)
{
    if (s_fake_active)
    {
        /* noise-free: no filtering, the slider position applies at once.
         * 0 % = THROTTLE_LOW, which pot_scale() already maps to 0 */
        const uint32_t raw = THROTTLE_LOW + ((s_fake_pm * (THROTTLE_HIGH - THROTTLE_LOW)) / FAKE_PM_MAX);
        s_pot_filt         = raw << POT_FILTER_SHIFT;
    }
    else
    {
        const uint32_t raw = (uint32_t)analogRead(PIN_POT);
        s_pot_filt         = s_pot_filt + raw - (s_pot_filt >> POT_FILTER_SHIFT);
    }

    if (s_pot_auto && ((s_pot_filt >> POT_FILTER_SHIFT) > POT_ABSENT_MAX))
    {
        s_pot_auto = false; /* throttle came alive: it owns the amplitude from now on */
        s_pot_mode = POT_AMPLITUDE;
    }

    if (s_pot_mode == POT_AMPLITUDE)
    {
        const uint32_t m = pot_scale(mod_max_pm());
        if (m != s_mod_pm)
        {
            s_mod_pm = m;
            return true;
        }
    }
    else if (s_pot_mode == POT_FREQUENCY)
    {
        const uint32_t f = FREQ_MIN_HZ + pot_scale(POT_FREQ_MAX_HZ - FREQ_MIN_HZ);
        if (f != s_freq_hz)
        {
            s_freq_hz = f;
            update_phase_inc();
            return true;
        }
    }
    return false;
}

/* Same start as at boot: read pin 15 settled; if nothing is there (< 0.1 V) outputs OFF until it rises */
static void pot_start(void)
{
    s_pot_filt = (uint32_t)analogRead(PIN_POT) << POT_FILTER_SHIFT;
    if ((s_pot_filt >> POT_FILTER_SHIFT) < POT_ABSENT_MAX)
    {
        s_pot_mode = POT_OFF;
        s_pot_auto = true;
        s_mod_pm   = 0U;
    }
    else
    {
        (void)pot_service();
    }
}

/* Fake throttle parser: "t<digits><CR/LF>" sets it, "t<CR/LF>" releases it.
 * Returns true when the character was used here (it must not go to handle_command()). */
static bool fake_rx(int c)
{
    if (!s_fake_parsing)
    {
        if (c != 't')
        {
            return false;
        }
        s_fake_parsing = true;
        s_fake_digits  = false;
        s_fake_acc     = 0U;
        return true;
    }
    if ((c >= '0') && (c <= '9'))
    {
        if (s_fake_acc <= FAKE_PM_MAX) /* stop growing once out of range, no overflow */
        {
            s_fake_acc = (s_fake_acc * 10U) + (uint32_t)(c - '0');
        }
        s_fake_digits = true;
        return true;
    }

    s_fake_parsing = false;
    if (s_fake_digits)
    {
        s_fake_pm = (s_fake_acc > FAKE_PM_MAX) ? FAKE_PM_MAX : s_fake_acc;
        if (!s_fake_active)
        {
            s_fake_active = true;
            s_pot_auto    = false;
            if (s_pot_mode == POT_OFF)
            {
                s_pot_mode = POT_AMPLITUDE; /* the slider owns the amplitude, like a real throttle */
            }
        }
    }
    else if (s_fake_active)
    {
        s_fake_active = false;
        pot_start(); /* back to pin 15, safe start: floating pin = outputs OFF */
    }
    (void)pot_service(); /* apply now, not at the next 10 ms pot tick */
    return (c == '\r') || (c == '\n'); /* any other terminator is a normal command: pass it on */
}

static void handle_command(int c)
{
    const bool pot_freq = (s_pot_mode == POT_FREQUENCY);
    const bool pot_amp  = (s_pot_mode == POT_AMPLITUDE);

    switch (c)
    {
        case '1': s_mode = MODE_SINE; break;
        case '2': s_mode = MODE_SVPWM; break;
        case '3': s_mode = MODE_DPWM; break;
        case '+': if (!pot_freq) { s_freq_hz += 5U; } break;
        case '-': if (!pot_freq) { s_freq_hz = (s_freq_hz > 5U) ? (s_freq_hz - 5U) : FREQ_MIN_HZ; } break;
        case '}': if (!pot_freq) { s_freq_hz += 50U; } break;
        case '{': if (!pot_freq) { s_freq_hz = (s_freq_hz > 50U) ? (s_freq_hz - 50U) : FREQ_MIN_HZ; } break;
        case ']': if (!pot_amp) { s_mod_pm += MOD_STEP_PM; } break;
        case '[': if (!pot_amp) { s_mod_pm = (s_mod_pm > MOD_STEP_PM) ? (s_mod_pm - MOD_STEP_PM) : 0U; } break;
        case 'p':
            if (s_pot_mode == POT_FREQUENCY)
            {
                s_freq_hz = FREQ_DEFAULT_HZ; /* don't stay at whatever the throttle left behind */
            }
            s_pot_mode = (pot_mode_t)((s_pot_mode + 1) % POT_MODE_COUNT);
            (void)pot_service(); /* take the pot position right away */
            break;
        case 'r': s_reverse = !s_reverse; break;
        case 's':
            s_running = !s_running;
            if (!s_running)
            {
                lows_all_off();
                write_outputs(0U, 0U, 0U);
                digitalWriteFast(PIN_SYNC, LOW);
            }
            break;
        case 'l':
            s_low_enable = !s_low_enable;
            if (!s_low_enable)
            {
                lows_all_off();
            }
            break;
        case 'd': dump_lut(); return;
        case 'w': pwm_dump_regs(); return;
        case 'u': throttle_pin_test(); return;
        case 'a': pwm_select(!s_pwm_sync); break;
        case '?': break;
        default: return; /* ignore CR/LF and unknown keys */
    }
    if (s_freq_hz > FREQ_MAX_HZ)
    {
        s_freq_hz = FREQ_MAX_HZ;
    }
    if (s_mod_pm > mod_max_pm())
    {
        s_mod_pm = mod_max_pm();
    }
    update_phase_inc();
    print_status();
}

/* ---- main ------------------------------------------------------------------------------ */
int main(void)
{
    /* low sides OFF first and for good */
    static const uint8_t low_pins[] = {PIN_AL, PIN_BL, PIN_CL};
    for (uint32_t i = 0U; i < sizeof(low_pins); i++)
    {
        pinMode(low_pins[i], OUTPUT);
        digitalWriteFast(low_pins[i], LOW);
    }

    pwm_init(); /* all high sides LOW (duty 0), centre-aligned, synchronised */

    pinMode(PIN_SYNC, OUTPUT);
    digitalWriteFast(PIN_SYNC, LOW);
    pinMode(PIN_LED, OUTPUT);

    update_phase_inc();

    analogReadResolution(POT_ADC_BITS);
    analogReadAveraging(4U);
    /* no throttle (< 0.1 V): outputs OFF (m = 0), use ']' or the fake throttle, until pin 15 rises
     * above 0.1 V; throttle present: it sets the amplitude from the start */
    pot_start();

    const uint32_t cycles_per_update = F_CPU_ACTUAL / SINE_TEST_UPDATE_HZ;
    uint32_t       next_update       = ARM_DWT_CYCCNT + cycles_per_update;
    uint32_t       last_led_ms       = millis();
    uint32_t       last_pot_ms       = last_led_ms;
    uint32_t       last_print_ms     = last_led_ms;
    bool           pot_changed       = false;
    uint32_t       last_print_raw    = s_pot_filt >> POT_FILTER_SHIFT;
    bool           was_connected     = false;

    for (;;)
    {
        /* fixed-rate duty update from the cycle counter (wrap-safe compare) */
        if ((int32_t)(ARM_DWT_CYCCNT - next_update) >= 0)
        {
            next_update += cycles_per_update;
            pwm_step();
        }

        /* background: everything below is short and runs between updates */
        const bool connected = (usb_configuration != 0U) && ((usb_cdc_line_rtsdtr & USB_SERIAL_DTR) != 0U);
        if (connected && !was_connected)
        {
            print_status();
        }
        was_connected = connected;

        if (usb_serial_available() > 0)
        {
            const int c = usb_serial_getchar();
            if (fake_rx(c))
            {
                pot_changed = true; /* status follows the slider (rate-limited below) */
            }
            else
            {
                handle_command(c);
                next_update = ARM_DWT_CYCCNT + cycles_per_update; /* don't burst-catch-up after printing */
            }
        }

        const uint32_t now = millis();

        /* pot: sampled at 100 Hz (analogRead is a few us, well inside one 50 us update slot) */
        if ((now - last_pot_ms) >= POT_READ_MS)
        {
            last_pot_ms = now;
            pot_changed = pot_service() || pot_changed;
            const uint32_t raw = s_pot_filt >> POT_FILTER_SHIFT;
            const uint32_t moved = (raw > last_print_raw) ? (raw - last_print_raw) : (last_print_raw - raw);
            pot_changed = pot_changed || (moved >= POT_PRINT_DELTA); /* show it even in OFF mode */
        }
        if (pot_changed && connected && ((now - last_print_ms) >= POT_PRINT_MS))
        {
            last_print_ms = now;
            pot_changed    = false;
            last_print_raw = s_pot_filt >> POT_FILTER_SHIFT;
            print_status();
        }

        if ((now - last_led_ms) >= (s_running ? 250U : 1000U))
        {
            last_led_ms = now;
            digitalToggleFast(PIN_LED);
        }
    }
}
