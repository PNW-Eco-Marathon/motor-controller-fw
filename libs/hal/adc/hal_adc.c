/**
 * @file hal_adc.c
 * @brief i.MX RT1062 ADC HAL implementation (register level, no Arduino analogRead()).
 */
#include "hal_adc.h"

#include <stddef.h>

#include "imxrt.h"

#define HAL_ADC_CONVERSION_TIMEOUT_CYCLES  (600U * 200U)     /* 200 us @ 600 MHz */
#define HAL_ADC_CALIBRATION_TIMEOUT_CYCLES (600000U * 50U)   /* 50 ms @ 600 MHz */
#define HAL_ADC_MAX_CHANNEL                15U

typedef struct
{
    IMXRT_ADCS_t *regs;
    bool         initialised;
} hal_adc_instance_data_t;

static hal_adc_instance_data_t s_adc[HAL_ADC_COUNT] = {
    [HAL_ADC_1] = {.regs = &IMXRT_ADC1, .initialised = false},
    [HAL_ADC_2] = {.regs = &IMXRT_ADC2, .initialised = false},
};

static bool hal_adc_wait(volatile uint32_t *reg, uint32_t mask, bool wait_for_set, uint32_t timeout_cycles)
{
    const uint32_t start = ARM_DWT_CYCCNT;
    while ((((*reg & mask) != 0U) != wait_for_set))
    {
        if ((ARM_DWT_CYCCNT - start) > timeout_cycles)
        {
            return false;
        }
    }
    return true;
}

static uint32_t hal_adc_average_bits(hal_adc_average_t average, uint32_t *gc_bits)
{
    *gc_bits = ADC_GC_AVGE;
    switch (average)
    {
        case HAL_ADC_AVERAGE_4:
            return ADC_CFG_AVGS(0);
        case HAL_ADC_AVERAGE_8:
            return ADC_CFG_AVGS(1);
        case HAL_ADC_AVERAGE_16:
            return ADC_CFG_AVGS(2);
        case HAL_ADC_AVERAGE_32:
            return ADC_CFG_AVGS(3);
        case HAL_ADC_AVERAGE_NONE:
        default:
            *gc_bits = 0U;
            return 0U;
    }
}

hal_adc_status_t hal_adc_init(hal_adc_instance_t adc, const hal_adc_config_t *config)
{
    if ((adc >= HAL_ADC_COUNT) || (config == NULL))
    {
        return HAL_ADC_ERR_PARAM;
    }

    IMXRT_ADCS_t *regs = s_adc[adc].regs;
    s_adc[adc].initialised = false;

    CCM_CCGR1 |= (adc == HAL_ADC_1) ? CCM_CCGR1_ADC1(CCM_CCGR_ON) : CCM_CCGR1_ADC2(CCM_CCGR_ON);

    uint32_t       gc_avg = 0U;
    const uint32_t cfg_avg = hal_adc_average_bits(config->hw_average, &gc_avg);

    /* 12-bit, long sample + 24 ADCK settling, async clock (ADACK) / 2, high-speed config */
    regs->CFG = ADC_CFG_MODE(2) | ADC_CFG_ADSTS(3) | ADC_CFG_ADLSMP | ADC_CFG_ADIV(1) | ADC_CFG_ADICLK(3) |
                ADC_CFG_ADHSC | cfg_avg;

    /* Calibration (must be redone after changing CFG) */
    regs->GS = ADC_GS_CALF; /* write-1-to-clear previous failure flag */
    regs->GC = gc_avg | ADC_GC_CAL;
    if (!hal_adc_wait(&regs->GC, ADC_GC_CAL, false, HAL_ADC_CALIBRATION_TIMEOUT_CYCLES))
    {
        return HAL_ADC_ERR_TIMEOUT;
    }
    if ((regs->GS & ADC_GS_CALF) != 0U)
    {
        return HAL_ADC_ERR_CALIBRATION;
    }

    s_adc[adc].initialised = true;
    return HAL_ADC_OK;
}

hal_adc_status_t hal_adc_input_init(const hal_adc_input_t *input)
{
    if ((input == NULL) || (input->adc >= HAL_ADC_COUNT) || (input->channel > HAL_ADC_MAX_CHANNEL) ||
        (input->pad_ctl == NULL))
    {
        return HAL_ADC_ERR_PARAM;
    }
    /* Pull-up/down and keeper distort high-impedance analog sources: switch them off */
    *input->pad_ctl &= ~(IOMUXC_PAD_PKE | IOMUXC_PAD_PUE);
    return HAL_ADC_OK;
}

hal_adc_status_t hal_adc_read(const hal_adc_input_t *input, uint16_t *raw)
{
    if ((input == NULL) || (raw == NULL) || (input->adc >= HAL_ADC_COUNT) || (input->channel > HAL_ADC_MAX_CHANNEL))
    {
        return HAL_ADC_ERR_PARAM;
    }
    if (!s_adc[input->adc].initialised)
    {
        return HAL_ADC_ERR_NOT_INIT;
    }

    IMXRT_ADCS_t *regs = s_adc[input->adc].regs;
    regs->HC0         = ADC_HC_ADCH(input->channel); /* writing HC0 starts the conversion */
    if (!hal_adc_wait(&regs->HS, ADC_HS_COCO0, true, HAL_ADC_CONVERSION_TIMEOUT_CYCLES))
    {
        return HAL_ADC_ERR_TIMEOUT;
    }
    *raw = (uint16_t)(regs->R0 & HAL_ADC_MAX_RAW); /* reading R0 clears COCO0 */
    return HAL_ADC_OK;
}

float hal_adc_raw_to_volts(uint16_t raw)
{
    return ((float)raw * HAL_ADC_VREF_V) / (float)HAL_ADC_MAX_RAW;
}

const char *hal_adc_status_str(hal_adc_status_t status)
{
    switch (status)
    {
        case HAL_ADC_OK:
            return "ok";
        case HAL_ADC_ERR_PARAM:
            return "bad parameter";
        case HAL_ADC_ERR_NOT_INIT:
            return "not initialised";
        case HAL_ADC_ERR_CALIBRATION:
            return "calibration failed";
        case HAL_ADC_ERR_TIMEOUT:
            return "timeout";
        default:
            return "unknown";
    }
}
