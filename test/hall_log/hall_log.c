/**
 * @file hall_log.c
 * @brief Bench test: log every hall sensor edge over USB serial, to find the pole-pair count
 *        and check the hall wiring. NO DRIVE: all six gate pins are held LOW the whole time.
 *
 * Standalone image (no FreeRTOS), built as target `hall_log`:
 *     cmake --build build --target hall_log
 *     python scripts/sem_tool.py flash --target hall_log
 * then on the PC:
 *     python scripts/hall_plot.py --revs 1      (capture, count, plot)
 *
 * Finding the pole pairs: put a mark on the shaft, start the capture (it resets the counters),
 * turn the shaft by hand exactly N full turns in one direction, stop. Then
 *     pole pairs = |net hall steps| / (6 * N)
 * (6 hall states per electrical cycle, pole-pair electrical cycles per mechanical turn.)
 *
 * Hall pins 6 / 7 / 8 (HALL_1 / 2 / 3, same as libs/bsp/teensy40/bsp.h).
 * state = bit0 HALL_1 | bit1 HALL_2 | bit2 HALL_3. For 120 deg halls the valid cycle is
 * 1 -> 3 -> 2 -> 6 -> 4 -> 5 -> 1 (one direction) and 0 / 7 never appear.
 *
 * Serial output (one record per line):
 *     # ...                                  comment / help
 *     R,<t_us>,<state>                       counters reset ('r'), t restarts at 0
 *     H,<t_us>,<state>                       hall edge: new state at t_us
 *     S,<t_us>,<state>,<edges>,<net>,<bad>,<dropped>   status, 2x per second
 *         edges   = all state changes since reset
 *         net     = forward minus backward steps along 1-3-2-6-4-5 (sign = direction)
 *         bad     = changes into 0/7 or jumps of 2-3 steps (missed edge, noise, wiring)
 *         dropped = edges lost because the PC did not read fast enough
 *
 * USB serial commands:
 *     r   reset counters and time
 *     u   toggle internal pull-ups on the hall pins (for open-collector halls without pull-ups)
 *     q   quiet: stop/start the H lines (status lines keep coming)
 *     ?   help
 */
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#include "core_pins.h"
#include "imxrt.h"
#include "usb_serial.h"

/* ---- configuration --------------------------------------------------------------------- */
#define PIN_HALL_1 6U
#define PIN_HALL_2 7U
#define PIN_HALL_3 8U
#define PIN_LED    13U

static const uint8_t s_gate_pins[] = {23U, 5U, 22U, 9U, 4U, 10U}; /* AH AL BH BL CH CL */

#define RING_SIZE      1024U /* power of two */
#define STATUS_MS      500U

/* position of each state in the 1-3-2-6-4-5 cycle, -1 = invalid (0 / 7) */
static const int8_t s_cycle_pos[8] = {-1, 0, 2, 1, 4, 5, 3, -1};

/* ---- shared with the ISR ----------------------------------------------------------------- */
typedef struct
{
    uint32_t t_us;
    uint8_t  state;
} hall_event_t;

static volatile hall_event_t s_ring[RING_SIZE];
static volatile uint32_t     s_head    = 0U; /* written by ISR */
static volatile uint32_t     s_tail    = 0U; /* written by main loop */
static volatile uint32_t     s_dropped = 0U;
static volatile uint32_t     s_edges   = 0U;
static volatile int32_t      s_net     = 0;
static volatile uint32_t     s_bad     = 0U;
static volatile uint8_t      s_state   = 0U;
static volatile uint8_t      s_last_valid = 0U; /* last state in 1..6 (0 = none yet) */
static volatile uint32_t     s_t0_us   = 0U;

static bool s_pullups = false;
static bool s_quiet   = false;

/* ---- helpers ----------------------------------------------------------------------------- */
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

static uint8_t hall_read(void)
{
    return (uint8_t)((digitalReadFast(PIN_HALL_1) ? 0x1U : 0x0U) | (digitalReadFast(PIN_HALL_2) ? 0x2U : 0x0U) |
                     (digitalReadFast(PIN_HALL_3) ? 0x4U : 0x0U));
}

/* any edge on any hall pin */
static void hall_isr(void)
{
    const uint32_t t     = micros();
    const uint8_t  state = hall_read();
    const uint8_t  prev  = s_state;
    if (state == prev)
    {
        return; /* glitch shorter than the ISR latency, or the second pin of a simultaneous edge */
    }
    s_state = state;
    s_edges++;

    /* count steps between VALID states, so a short glitch through 0/7 does not lose a step */
    const int8_t pa = s_cycle_pos[s_last_valid];
    const int8_t pb = s_cycle_pos[state];
    if (pb < 0)
    {
        s_bad++;
    }
    else
    {
        if (pa >= 0)
        {
            const int32_t d = ((int32_t)pb - (int32_t)pa + 6) % 6; /* 1 = forward, 5 = backward */
            if (d == 1)
            {
                s_net++;
            }
            else if (d == 5)
            {
                s_net--;
            }
            else if (d != 0)
            {
                s_bad++;
            }
        }
        s_last_valid = state;
    }

    const uint32_t head = s_head;
    if ((head - s_tail) >= RING_SIZE)
    {
        s_dropped++;
        return;
    }
    s_ring[head & (RING_SIZE - 1U)].t_us  = t - s_t0_us;
    s_ring[head & (RING_SIZE - 1U)].state = state;
    s_head                                = head + 1U;
}

static void hall_pins_config(bool pullups)
{
    const uint8_t mode = pullups ? INPUT_PULLUP : INPUT;
    pinMode(PIN_HALL_1, mode);
    pinMode(PIN_HALL_2, mode);
    pinMode(PIN_HALL_3, mode);
}

static void reset_counters(void)
{
    __disable_irq();
    s_t0_us   = micros();
    s_state      = hall_read();
    s_last_valid = s_state; /* 0 / 7 map to -1: "none yet" */
    s_edges   = 0U;
    s_net     = 0;
    s_bad     = 0U;
    s_dropped = 0U;
    s_tail    = s_head; /* discard what is queued */
    __enable_irq();
    out_printf("R,0,%u\r\n", (unsigned)s_state);
}

static void print_help(void)
{
    out_printf("# hall_log: pins %u/%u/%u, state = bit0 H1 | bit1 H2 | bit2 H3, pull-ups %s, gates all OFF\r\n",
               (unsigned)PIN_HALL_1, (unsigned)PIN_HALL_2, (unsigned)PIN_HALL_3, s_pullups ? "ON" : "off");
    out_printf("# pole pairs = |net| / (6 * turns). Keys: r reset  u pull-ups  q quiet  ? help\r\n");
    out_printf("# S,t_us,state,edges,net,bad,dropped\r\n");
    usb_serial_flush_output();
}

static void print_status(void)
{
    __disable_irq();
    const uint32_t t       = micros() - s_t0_us;
    const uint8_t  state   = s_state;
    const uint32_t edges   = s_edges;
    const int32_t  net     = s_net;
    const uint32_t bad     = s_bad;
    const uint32_t dropped = s_dropped;
    __enable_irq();
    out_printf("S,%lu,%u,%lu,%ld,%lu,%lu\r\n", (unsigned long)t, (unsigned)state, (unsigned long)edges, (long)net,
               (unsigned long)bad, (unsigned long)dropped);
}

static void handle_command(int c)
{
    switch (c)
    {
        case 'r': reset_counters(); break;
        case 'u':
            s_pullups = !s_pullups;
            hall_pins_config(s_pullups);
            delay(2);
            reset_counters();
            print_help();
            break;
        case 'q': s_quiet = !s_quiet; break;
        case '?': print_help(); break;
        default: break;
    }
}

/* ---- main ------------------------------------------------------------------------------ */
int main(void)
{
    /* no drive at all: every gate pin LOW */
    for (uint32_t i = 0U; i < sizeof(s_gate_pins); i++)
    {
        pinMode(s_gate_pins[i], OUTPUT);
        digitalWriteFast(s_gate_pins[i], LOW);
    }
    pinMode(PIN_LED, OUTPUT);

    hall_pins_config(s_pullups);
    s_state      = hall_read();
    s_last_valid = s_state;
    s_t0_us      = micros();
    attachInterrupt(PIN_HALL_1, hall_isr, CHANGE);
    attachInterrupt(PIN_HALL_2, hall_isr, CHANGE);
    attachInterrupt(PIN_HALL_3, hall_isr, CHANGE);

    uint32_t last_status_ms = millis();
    bool     was_connected  = false;

    for (;;)
    {
        const bool connected = (usb_configuration != 0U) && ((usb_cdc_line_rtsdtr & USB_SERIAL_DTR) != 0U);
        if (connected && !was_connected)
        {
            print_help();
        }
        was_connected = connected;

        if (usb_serial_available() > 0)
        {
            handle_command(usb_serial_getchar());
        }

        /* drain the edge ring; when nobody listens, keep only the newest edges */
        while (s_tail != s_head)
        {
            const uint32_t     tail = s_tail;
            const hall_event_t ev   = {s_ring[tail & (RING_SIZE - 1U)].t_us, s_ring[tail & (RING_SIZE - 1U)].state};
            s_tail                  = tail + 1U;
            if (connected && !s_quiet)
            {
                out_printf("H,%lu,%u\r\n", (unsigned long)ev.t_us, (unsigned)ev.state);
            }
        }

        const uint32_t now = millis();
        if ((now - last_status_ms) >= STATUS_MS)
        {
            last_status_ms = now;
            if (connected)
            {
                print_status();
                usb_serial_flush_output();
            }
            digitalToggleFast(PIN_LED);
        }
    }
}
