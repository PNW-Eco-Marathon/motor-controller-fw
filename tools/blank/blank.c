/**
 * @file blank.c
 * @brief "Erased" image. Loading it wipes the application from flash.
 *
 * The Teensy 4 bootloader erases the program area of flash before writing, so flashing this
 * tiny image leaves the board with no application code. USB serial stays enumerated (the
 * core's ResetHandler starts it) so the next `flash` can still reboot the board into the
 * bootloader without pressing the button. The LED stays OFF so you can see the board is blank.
 */
#include "core_pins.h"

int main(void)
{
    for (;;)
    {
        yield();
    }
}
