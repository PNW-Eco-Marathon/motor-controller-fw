/**
 * @file gates_off.c
 * @brief Bench safety image: holds ALL SIX gate pins LOW and does nothing else.
 *
 * Use it to separate hardware from firmware when the power stage draws current:
 *     cmake --build build --target gates_off
 *     python scripts/sem_tool.py flash --target gates_off
 * With this image running, the firmware commands every MOSFET OFF (assuming the gate driver
 * inputs are active-HIGH, as the motor firmware assumes). If the bus supply still draws more than
 * the gate-driver quiescent current + the loads, the cause is NOT switching firmware: a shorted
 * MOSFET, wiring, or a gate driver input that is active-LOW (LOW = MOSFET ON).
 *
 * Pins 20 and 21 are wired to 5 and 4 on the PCB: they are left as inputs (never driven).
 * LED blinks slowly (1 s) and USB serial prints the pin states once per second.
 */
#include <stdint.h>
#include <stdio.h>

#include "core_pins.h"
#include "usb_serial.h"

static const uint8_t s_gates[6]       = {23U, 5U, 22U, 9U, 4U, 10U}; /* AH AL BH BL CH CL */
static const char   *const s_names[6] = {"AH", "AL", "BH", "BL", "CH", "CL"};

int main(void)
{
    for (uint32_t i = 0U; i < 6U; i++) /* first thing: every gate pin driven LOW */
    {
        digitalWriteFast(s_gates[i], LOW);
        pinMode(s_gates[i], OUTPUT);
        digitalWriteFast(s_gates[i], LOW);
    }
    pinMode(13U, OUTPUT);

    uint32_t last = millis();
    for (;;)
    {
        if ((millis() - last) >= 1000U)
        {
            last = millis();
            digitalToggleFast(13U);
            char     buf[128];
            uint32_t n = (uint32_t)snprintf(buf, sizeof(buf), "gates_off: ");
            for (uint32_t i = 0U; i < 6U; i++)
            {
                n += (uint32_t)snprintf(buf + n, sizeof(buf) - n, "%s(pin %u)=%u ", s_names[i], (unsigned)s_gates[i],
                                        (unsigned)digitalReadFast(s_gates[i]));
            }
            n += (uint32_t)snprintf(buf + n, sizeof(buf) - n, " -> all MOSFETs commanded OFF\r\n");
            usb_serial_write(buf, n < sizeof(buf) ? n : sizeof(buf) - 1U);
        }
        yield();
    }
}
