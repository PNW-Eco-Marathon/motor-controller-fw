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

/* ---- capture: PIT3 -> XBAR -> ADC_ETC trigger 0 -> ADC1 -> DMA channel 31 ---- */
#define HAL_ADC_CAPTURE_PIT_CLOCK_HZ       24000000U   /* PERCLK = 24 MHz oscillator (core startup.c) */
#define HAL_ADC_CAPTURE_DMA_CHANNEL        31U
#define HAL_ADC_CAPTURE_DMA_TCD_BASE       0x400E9000U /* same address the core's DMAChannel uses */
#define HAL_ADC_CAPTURE_ETC_TRIGGER        0U          /* ADC_ETC triggers 0..3 drive ADC1 */
#define HAL_ADC_CAPTURE_HC_EXTERNAL        16U         /* ADCH value: channel selected by ADC_ETC */
#define HAL_ADC_CAPTURE_SAMPLES_PER_TCD    32000U      /* one TCD is limited to 32767 transfers */
#define HAL_ADC_CAPTURE_MAX_TCDS           (HAL_ADC_CAPTURE_MAX_SAMPLES / HAL_ADC_CAPTURE_SAMPLES_PER_TCD)

/* eDMA transfer control descriptor, hardware layout */
typedef struct
{
    uint32_t saddr;
    int16_t  soff;
    uint16_t attr;
    uint32_t nbytes;
    int32_t  slast;
    uint32_t daddr;
    int16_t  doff;
    uint16_t citer;
    int32_t  dlastsga;
    uint16_t csr;
    uint16_t biter;
} hal_adc_dma_tcd_t;

_Static_assert(sizeof(hal_adc_dma_tcd_t) == 32U, "eDMA TCD must be 32 bytes");

void xbar_connect(unsigned int input, unsigned int output); /* Teensy core, pwm.c */

typedef struct
{
    IMXRT_ADCS_t *regs;
    bool         initialised;
} hal_adc_instance_data_t;

static hal_adc_instance_data_t s_adc[HAL_ADC_COUNT] = {
    [HAL_ADC_1] = {.regs = &IMXRT_ADC1, .initialised = false},
    [HAL_ADC_2] = {.regs = &IMXRT_ADC2, .initialised = false},
};

static uint16_t *s_capture_buffer = NULL;
static uint32_t  s_capture_bytes  = 0U;
static uint32_t  s_stream_samples = 0U; /* ring length while a stream runs, 0 otherwise */

static void hal_adc_dma_trigger_start(const hal_adc_input_t *input, const hal_adc_dma_tcd_t *first, uint32_t rate_hz);

static volatile hal_adc_dma_tcd_t *hal_adc_dma_hw_tcd(void)
{
    return (volatile hal_adc_dma_tcd_t *)(HAL_ADC_CAPTURE_DMA_TCD_BASE + (HAL_ADC_CAPTURE_DMA_CHANNEL * 32U));
}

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

hal_adc_status_t hal_adc_capture_start(const hal_adc_input_t *input, uint16_t *buffer, uint32_t samples,
                                       uint32_t rate_hz)
{
    /* Scatter-gather list: a capture longer than one TCD continues through these (DTCM: not cached) */
    static hal_adc_dma_tcd_t s_tcds[HAL_ADC_CAPTURE_MAX_TCDS] __attribute__((aligned(32)));

    if ((input == NULL) || (buffer == NULL) || (input->adc != HAL_ADC_1) || (input->channel > HAL_ADC_MAX_CHANNEL) ||
        (samples == 0U) || (samples > HAL_ADC_CAPTURE_MAX_SAMPLES) || (rate_hz == 0U) ||
        (rate_hz > (HAL_ADC_CAPTURE_PIT_CLOCK_HZ / 2U)) || (((uint32_t)buffer & 31U) != 0U))
    {
        return HAL_ADC_ERR_PARAM;
    }
    if (!s_adc[HAL_ADC_1].initialised)
    {
        return HAL_ADC_ERR_NOT_INIT;
    }

    IMXRT_ADCS_t *regs = s_adc[HAL_ADC_1].regs;

    /* Nothing cached may be written back over the samples later */
    arm_dcache_delete(buffer, samples * sizeof(uint16_t));
    s_capture_buffer = buffer;
    s_capture_bytes  = samples * sizeof(uint16_t);

    /* Build the DMA list: one 16-bit transfer from R0 per conversion */
    uint32_t  tcd_count = 0U;
    uint32_t  remaining = samples;
    uint16_t *dest      = buffer;
    while (remaining > 0U)
    {
        const uint32_t     count = (remaining > HAL_ADC_CAPTURE_SAMPLES_PER_TCD) ? HAL_ADC_CAPTURE_SAMPLES_PER_TCD : remaining;
        hal_adc_dma_tcd_t *tcd   = &s_tcds[tcd_count];

        tcd->saddr  = (uint32_t)&regs->R0;
        tcd->soff   = 0;
        tcd->attr   = (uint16_t)(DMA_TCD_ATTR_SSIZE(DMA_TCD_ATTR_SIZE_16BIT) | DMA_TCD_ATTR_DSIZE(DMA_TCD_ATTR_SIZE_16BIT));
        tcd->nbytes = sizeof(uint16_t);
        tcd->slast  = 0;
        tcd->daddr  = (uint32_t)dest;
        tcd->doff   = (int16_t)sizeof(uint16_t);
        tcd->citer  = (uint16_t)count;
        tcd->biter  = (uint16_t)count;

        remaining -= count;
        dest += count;
        tcd_count++;

        if (remaining > 0U)
        {
            tcd->dlastsga = (int32_t)(uint32_t)&s_tcds[tcd_count]; /* continue with the next TCD */
            tcd->csr      = DMA_TCD_CSR_ESG;
        }
        else
        {
            tcd->dlastsga = 0;
            tcd->csr      = DMA_TCD_CSR_DREQ; /* last one: hardware clears the channel's request enable */
        }
    }

    s_stream_samples = 0U;
    hal_adc_dma_trigger_start(input, &s_tcds[0], rate_hz);
    return HAL_ADC_OK;
}

/* Loads the first TCD into DMA channel 31, then starts PIT3 -> XBAR -> ADC_ETC -> ADC1 conversions */
static void hal_adc_dma_trigger_start(const hal_adc_input_t *input, const hal_adc_dma_tcd_t *first, uint32_t rate_hz)
{
    IMXRT_ADCS_t *regs = s_adc[HAL_ADC_1].regs;

    /* DMA channel, set up the same way as the core's DMAChannel::begin() */
    CCM_CCGR5 |= CCM_CCGR5_DMA(CCM_CCGR_ON);
    DMA_CR   = DMA_CR_GRP1PRI | DMA_CR_EMLM | DMA_CR_EDBG;
    DMA_CERQ = HAL_ADC_CAPTURE_DMA_CHANNEL;
    DMA_CERR = HAL_ADC_CAPTURE_DMA_CHANNEL;
    DMA_CINT = HAL_ADC_CAPTURE_DMA_CHANNEL;

    volatile hal_adc_dma_tcd_t *hw = hal_adc_dma_hw_tcd();
    hw->csr      = 0U; /* also clears DONE from an earlier capture; required before setting ESG */
    hw->saddr    = first->saddr;
    hw->soff     = first->soff;
    hw->attr     = first->attr;
    hw->nbytes   = first->nbytes;
    hw->slast    = first->slast;
    hw->daddr    = first->daddr;
    hw->doff     = first->doff;
    hw->citer    = first->citer;
    hw->biter    = first->biter;
    hw->dlastsga = first->dlastsga;
    asm volatile("dsb" : : : "memory"); /* the list must be in place before DMA can load it */
    hw->csr = first->csr;

    /* ADC: conversions start from the hardware trigger and request DMA when complete */
    regs->CFG |= ADC_CFG_ADTRG;
    regs->GC |= ADC_GC_DMAEN;
    (void)regs->R0; /* drop any stale result so it cannot become sample 0 */

    DMAMUX_CHCFG31 = DMAMUX_SOURCE_ADC1 | DMAMUX_CHCFG_ENBL;
    DMA_SERQ       = HAL_ADC_CAPTURE_DMA_CHANNEL;

    /* Trigger path: PIT3 -> XBAR -> ADC_ETC trigger 0 -> ADC1 HC0 on the wanted channel */
    CCM_CCGR2 |= CCM_CCGR2_XBAR1(CCM_CCGR_ON);
    xbar_connect(XBARA1_IN_PIT_TRIGGER3, XBARA1_OUT_ADC_ETC_TRIG00 + HAL_ADC_CAPTURE_ETC_TRIGGER);

    if ((ADC_ETC_CTRL & ADC_ETC_CTRL_SOFTRST) != 0U)
    {
        ADC_ETC_CTRL &= ~ADC_ETC_CTRL_SOFTRST; /* ADC_ETC comes out of reset held in soft reset */
    }
    ADC_ETC_CTRL |= ADC_ETC_CTRL_TSC_BYPASS | ADC_ETC_CTRL_TRIG_ENABLE(1U << HAL_ADC_CAPTURE_ETC_TRIGGER);
    IMXRT_ADC_ETC.TRIG[HAL_ADC_CAPTURE_ETC_TRIGGER].CTRL = ADC_ETC_TRIG_CTRL_TRIG_CHAIN(0U);
    IMXRT_ADC_ETC.TRIG[HAL_ADC_CAPTURE_ETC_TRIGGER].CHAIN_1_0 =
        ADC_ETC_TRIG_CHAIN_HWTS0(1U) | ADC_ETC_TRIG_CHAIN_CSEL0(input->channel);
    regs->HC0 = ADC_HC_ADCH(HAL_ADC_CAPTURE_HC_EXTERNAL);

    /* Last: start the timer, which starts the conversions */
    CCM_CCGR1 |= CCM_CCGR1_PIT(CCM_CCGR_ON);
    PIT_MCR    = 0U;
    PIT_TCTRL3 = 0U;
    PIT_LDVAL3 = (HAL_ADC_CAPTURE_PIT_CLOCK_HZ / rate_hz) - 1U;
    PIT_TCTRL3 = PIT_TCTRL_TEN;
}

hal_adc_status_t hal_adc_stream_start(const hal_adc_input_t *input, uint16_t *buffer, uint32_t samples,
                                      uint32_t rate_hz)
{
    if ((input == NULL) || (buffer == NULL) || (input->adc != HAL_ADC_1) || (input->channel > HAL_ADC_MAX_CHANNEL) ||
        (samples == 0U) || (samples > HAL_ADC_STREAM_MAX_SAMPLES) || (rate_hz == 0U) ||
        (rate_hz > (HAL_ADC_CAPTURE_PIT_CLOCK_HZ / 2U)) || (((uint32_t)buffer & 31U) != 0U))
    {
        return HAL_ADC_ERR_PARAM;
    }
    if (!s_adc[HAL_ADC_1].initialised)
    {
        return HAL_ADC_ERR_NOT_INIT;
    }

    arm_dcache_delete(buffer, samples * sizeof(uint16_t));
    s_capture_buffer = buffer;
    s_capture_bytes  = samples * sizeof(uint16_t);
    s_stream_samples = samples;

    /* One TCD that rewinds DADDR to the start of the buffer at the end of each major loop.
     * CSR stays 0: no DREQ, so the channel keeps running until hal_adc_stream_stop(). */
    static hal_adc_dma_tcd_t s_ring_tcd __attribute__((aligned(32)));
    s_ring_tcd.saddr    = (uint32_t)&s_adc[HAL_ADC_1].regs->R0;
    s_ring_tcd.soff     = 0;
    s_ring_tcd.attr     = (uint16_t)(DMA_TCD_ATTR_SSIZE(DMA_TCD_ATTR_SIZE_16BIT) | DMA_TCD_ATTR_DSIZE(DMA_TCD_ATTR_SIZE_16BIT));
    s_ring_tcd.nbytes   = sizeof(uint16_t);
    s_ring_tcd.slast    = 0;
    s_ring_tcd.daddr    = (uint32_t)buffer;
    s_ring_tcd.doff     = (int16_t)sizeof(uint16_t);
    s_ring_tcd.citer    = (uint16_t)samples;
    s_ring_tcd.biter    = (uint16_t)samples;
    s_ring_tcd.dlastsga = -(int32_t)(samples * sizeof(uint16_t));
    s_ring_tcd.csr      = 0U;

    hal_adc_dma_trigger_start(input, &s_ring_tcd, rate_hz);
    return HAL_ADC_OK;
}

uint32_t hal_adc_stream_write_index(void)
{
    if ((s_stream_samples == 0U) || (s_capture_buffer == NULL))
    {
        return 0U;
    }
    const uint32_t daddr = hal_adc_dma_hw_tcd()->daddr;
    const uint32_t index = (daddr - (uint32_t)s_capture_buffer) / sizeof(uint16_t);
    return (index < s_stream_samples) ? index : 0U;
}

void hal_adc_stream_copy(uint16_t *dst, uint32_t index, uint32_t count)
{
    if ((dst == NULL) || (s_stream_samples == 0U) || (s_capture_buffer == NULL) || (count > s_stream_samples))
    {
        return;
    }
    index %= s_stream_samples;
    while (count > 0U)
    {
        const uint32_t to_end = s_stream_samples - index;
        const uint32_t n      = (count < to_end) ? count : to_end;
        const uint16_t *src   = &s_capture_buffer[index];

        /* Only DMA writes the ring, so dropping cached lines loses nothing and forces fresh reads */
        arm_dcache_delete((void *)src, n * sizeof(uint16_t));
        for (uint32_t i = 0U; i < n; i++)
        {
            dst[i] = (uint16_t)(src[i] & HAL_ADC_MAX_RAW);
        }
        dst += n;
        count -= n;
        index = 0U;
    }
}

bool hal_adc_stream_has_error(void)
{
    return (DMA_ERR & (1UL << HAL_ADC_CAPTURE_DMA_CHANNEL)) != 0U;
}

hal_adc_status_t hal_adc_stream_stop(void)
{
    s_stream_samples = 0U;
    return hal_adc_capture_stop();
}

bool hal_adc_capture_is_done(void)
{
    const uint32_t channel_bit = 1UL << HAL_ADC_CAPTURE_DMA_CHANNEL;
    return ((DMA_ERQ & channel_bit) == 0U) || ((DMA_ERR & channel_bit) != 0U);
}

hal_adc_status_t hal_adc_capture_stop(void)
{
    IMXRT_ADCS_t *regs = s_adc[HAL_ADC_1].regs;

    PIT_TCTRL3 = 0U;
    ADC_ETC_CTRL &= ~ADC_ETC_CTRL_TRIG_ENABLE(1U << HAL_ADC_CAPTURE_ETC_TRIGGER);
    IMXRT_ADC_ETC.TRIG[HAL_ADC_CAPTURE_ETC_TRIGGER].CHAIN_1_0 = 0U;

    DMA_CERQ       = HAL_ADC_CAPTURE_DMA_CHANNEL;
    DMAMUX_CHCFG31 = 0U;
    regs->GC &= ~ADC_GC_DMAEN;
    regs->CFG &= ~ADC_CFG_ADTRG;

    const bool dma_error = (DMA_ERR & (1UL << HAL_ADC_CAPTURE_DMA_CHANNEL)) != 0U;
    DMA_CERR = HAL_ADC_CAPTURE_DMA_CHANNEL;

    /* DMA wrote to memory directly: the CPU must not read older cached data */
    if (s_capture_buffer != NULL)
    {
        arm_dcache_delete(s_capture_buffer, s_capture_bytes);
        s_capture_buffer = NULL;
    }

    return dma_error ? HAL_ADC_ERR_CAPTURE : HAL_ADC_OK;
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
        case HAL_ADC_ERR_CAPTURE:
            return "capture DMA error";
        default:
            return "unknown";
    }
}
