/**
 * @file bsp.c
 * @brief Teensy 4.0 board support implementation (wraps the C API of the PJRC core).
 */
#include "bsp.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "core_pins.h"
#include "usb_serial.h"

#define BSP_DEBUG_PRINTF_BUFFER_SIZE 256U
#define BSP_DEBUG_DTR_SETTLE_MS      15U /**< same settle time the core's Serial uses */

const hal_adc_input_t BSP_ADC_INPUT_A0 = {
    .adc     = HAL_ADC_1,
    .channel = 7U, /* GPIO_AD_B1_02 = ADC1_IN7 (also ADC2_IN7) */
    .pad_ctl = &IOMUXC_SW_PAD_CTL_PAD_GPIO_AD_B1_02,
    .name    = "A0",
};

void bsp_init(void)
{
    pinMode(BSP_PIN_LED_STATUS, OUTPUT);
    digitalWriteFast(BSP_PIN_LED_STATUS, LOW);
    /* USB CDC is already initialised by ResetHandler (usb_init) before main() */
}

void bsp_led_set(bool on)
{
    digitalWriteFast(BSP_PIN_LED_STATUS, on ? HIGH : LOW);
}

void bsp_led_toggle(void)
{
    digitalToggleFast(BSP_PIN_LED_STATUS);
}

uint32_t bsp_millis(void)
{
    return millis();
}

void bsp_delay_ms(uint32_t ms)
{
    delay(ms);
}

uint32_t bsp_cpu_freq_hz(void)
{
    return F_CPU_ACTUAL;
}

uint32_t bsp_cpu_id(void)
{
    return SCB_CPUID;
}

float bsp_cpu_temperature_c(void)
{
    return tempmonGetTemp();
}

void bsp_enter_bootloader(void)
{
    _reboot_Teensyduino_();
}

void bsp_idle(void)
{
    yield();
}

bool bsp_debug_is_connected(void)
{
    return (usb_configuration != 0U) && ((usb_cdc_line_rtsdtr & USB_SERIAL_DTR) != 0U) &&
           ((uint32_t)(systick_millis_count - usb_cdc_line_rtsdtr_millis) >= BSP_DEBUG_DTR_SETTLE_MS);
}

bool bsp_debug_wait_for_host(uint32_t timeout_ms)
{
    const uint32_t start = millis();
    while (!bsp_debug_is_connected() && ((millis() - start) < timeout_ms))
    {
        yield();
    }
    return bsp_debug_is_connected();
}

int bsp_debug_read_char(void)
{
    if (usb_serial_available() <= 0)
    {
        return -1;
    }
    return usb_serial_getchar();
}

void bsp_debug_write(const char *text)
{
    if (text == NULL)
    {
        return;
    }
    (void)usb_serial_write(text, (uint32_t)strlen(text));
}

void bsp_debug_printf(const char *fmt, ...)
{
    char    buffer[BSP_DEBUG_PRINTF_BUFFER_SIZE];
    va_list args;

    va_start(args, fmt);
    const int len = vsnprintf(buffer, sizeof(buffer), fmt, args);
    va_end(args);

    if (len <= 0)
    {
        return;
    }
    const uint32_t out_len = ((uint32_t)len < sizeof(buffer)) ? (uint32_t)len : (uint32_t)(sizeof(buffer) - 1U);
    (void)usb_serial_write(buffer, out_len);
}

void bsp_debug_flush(void)
{
    usb_serial_flush_output();
}
