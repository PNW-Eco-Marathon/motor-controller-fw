/**
 * @file bsp.c
 * @brief Teensy 4.0 board support implementation (wraps the C API of the PJRC core).
 */
#include "bsp.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "avr/eeprom.h"     /* E2END */
#include "avr_functions.h"  /* eeprom_read_block / eeprom_write_block (flash emulation) */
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

const hal_adc_input_t BSP_ADC_INPUT_A2 = {
    .adc     = HAL_ADC_1,
    .channel = 12U, /* GPIO_AD_B1_07 = ADC1_IN12 */
    .pad_ctl = &IOMUXC_SW_PAD_CTL_PAD_GPIO_AD_B1_07,
    .name    = "A2",
};

const hal_adc_input_t BSP_ADC_INPUT_A3 = {
    .adc     = HAL_ADC_1,
    .channel = 11U, /* GPIO_AD_B1_06 = ADC1_IN11 */
    .pad_ctl = &IOMUXC_SW_PAD_CTL_PAD_GPIO_AD_B1_06,
    .name    = "A3",
};

const hal_adc_input_t BSP_ADC_INPUT_THROTTLE = {
    .adc     = HAL_ADC_2,
    .channel = 8U, /* GPIO_AD_B1_03 = ADC2_IN8 (also ADC1_IN8) */
    .pad_ctl = &IOMUXC_SW_PAD_CTL_PAD_GPIO_AD_B1_03,
    .name    = "throttle",
};

static void (*s_debug_lock)(void)   = NULL;
static void (*s_debug_unlock)(void) = NULL;

static void bsp_debug_lock(void)
{
    if (s_debug_lock != NULL)
    {
        s_debug_lock();
    }
}

static void bsp_debug_unlock(void)
{
    if (s_debug_unlock != NULL)
    {
        s_debug_unlock();
    }
}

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

void bsp_gate_init(uint32_t pwm_freq_hz)
{
    static const uint8_t gate_pins[] = {
        BSP_PIN_GATE_AH, BSP_PIN_GATE_AL, BSP_PIN_GATE_BH, BSP_PIN_GATE_BL, BSP_PIN_GATE_CH, BSP_PIN_GATE_CL,
    };
    for (uint32_t i = 0U; i < (sizeof(gate_pins) / sizeof(gate_pins[0])); i++)
    {
        pinMode(gate_pins[i], OUTPUT);
        digitalWriteFast(gate_pins[i], LOW);
        analogWriteFrequency(gate_pins[i], (float)pwm_freq_hz);
    }
    bsp_gate_write(0U, 0U, 0U, false, false, false);
}

void bsp_gate_write(uint8_t ah, uint8_t bh, uint8_t ch, bool al, bool bl, bool cl)
{
    /* 1) break: switch off everything that must be off */
    if (ah == 0U)
    {
        analogWrite(BSP_PIN_GATE_AH, 0);
    }
    if (bh == 0U)
    {
        analogWrite(BSP_PIN_GATE_BH, 0);
    }
    if (ch == 0U)
    {
        analogWrite(BSP_PIN_GATE_CH, 0);
    }
    if (!al)
    {
        digitalWriteFast(BSP_PIN_GATE_AL, LOW);
    }
    if (!bl)
    {
        digitalWriteFast(BSP_PIN_GATE_BL, LOW);
    }
    if (!cl)
    {
        digitalWriteFast(BSP_PIN_GATE_CL, LOW);
    }

    /* 2) make: switch on the new ones */
    if (ah != 0U)
    {
        analogWrite(BSP_PIN_GATE_AH, ah);
    }
    if (bh != 0U)
    {
        analogWrite(BSP_PIN_GATE_BH, bh);
    }
    if (ch != 0U)
    {
        analogWrite(BSP_PIN_GATE_CH, ch);
    }
    if (al)
    {
        digitalWriteFast(BSP_PIN_GATE_AL, HIGH);
    }
    if (bl)
    {
        digitalWriteFast(BSP_PIN_GATE_BL, HIGH);
    }
    if (cl)
    {
        digitalWriteFast(BSP_PIN_GATE_CL, HIGH);
    }
}

void bsp_hall_init(void (*isr)(void))
{
    pinMode(BSP_PIN_HALL_1, INPUT);
    pinMode(BSP_PIN_HALL_2, INPUT);
    pinMode(BSP_PIN_HALL_3, INPUT);
    if (isr != NULL)
    {
        attachInterrupt(BSP_PIN_HALL_1, isr, CHANGE);
        attachInterrupt(BSP_PIN_HALL_2, isr, CHANGE);
        attachInterrupt(BSP_PIN_HALL_3, isr, CHANGE);
    }
}

uint8_t bsp_hall_read_raw(void)
{
    return (uint8_t)((digitalReadFast(BSP_PIN_HALL_1) ? 0x1U : 0x0U) | (digitalReadFast(BSP_PIN_HALL_2) ? 0x2U : 0x0U) |
                     (digitalReadFast(BSP_PIN_HALL_3) ? 0x4U : 0x0U));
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

/* E2END in the core's avr/eeprom.h is 0x437 for Teensy 4.0 -> 1080 bytes */
_Static_assert(BSP_NVM_SIZE == (E2END + 1), "BSP_NVM_SIZE must match the core's EEPROM size");

bool bsp_nvm_read(uint32_t offset, void *buf, uint32_t len)
{
    if ((buf == NULL) || (offset > BSP_NVM_SIZE) || (len > (BSP_NVM_SIZE - offset)))
    {
        return false;
    }
    eeprom_read_block(buf, (const void *)offset, len);
    return true;
}

bool bsp_nvm_write(uint32_t offset, const void *buf, uint32_t len)
{
    if ((buf == NULL) || (offset > BSP_NVM_SIZE) || (len > (BSP_NVM_SIZE - offset)))
    {
        return false;
    }
    eeprom_write_block(buf, (void *)offset, len); /* writes only bytes that differ */
    return true;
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

void bsp_debug_set_lock(void (*lock)(void), void (*unlock)(void))
{
    s_debug_lock   = lock;
    s_debug_unlock = unlock;
}

void bsp_debug_write(const char *text)
{
    if (text == NULL)
    {
        return;
    }
    bsp_debug_lock();
    (void)usb_serial_write(text, (uint32_t)strlen(text));
    bsp_debug_unlock();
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
    bsp_debug_lock();
    (void)usb_serial_write(buffer, out_len);
    bsp_debug_unlock();
}

bool bsp_debug_write_bytes(const void *data, uint32_t length)
{
    if ((data == NULL) || (length == 0U))
    {
        return false;
    }
    bsp_debug_lock();
    const int sent = usb_serial_write(data, length);
    bsp_debug_unlock();
    return (sent > 0) && ((uint32_t)sent == length);
}

void bsp_debug_flush(void)
{
    usb_serial_flush_output();
}
