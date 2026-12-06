#include "sc_board.h"
#include "stm32g0xx.h"

/* HSI16 only; PA13/14 are left at reset SWD settings. */
#define CONTROL_MASK ((1u << 3) | (1u << 4) | (1u << 5) | (1u << 6))
#define LED_MASK ((1u << 7) | (1u << 8))
#define PFM_PIN_MASK (1u << 9)
#ifdef SC_TARGET_G030K6
#define SC_NVM_PAGE_ADDR 0x08007800u
#define SC_NVM_PAGE_NUM  15u
#else
#define SC_NVM_PAGE_ADDR 0x0800F800u
#define SC_NVM_PAGE_NUM  31u
#endif
#define SC_NVM_MAGIC     0x53434E56u /* "SCNV" */
#define TX_SIZE 512u
#define RX_SIZE 128u
#define VREFINT_CAL_ADDRESS ((const uint16_t *)0x1FFF75AAu)

static volatile uint32_t tick_ms;
static uint32_t reset_flags;
static volatile uint16_t tx_head, tx_tail, rx_head, rx_tail;
static volatile uint32_t uart_drops;
static volatile bool rx_corrupt;
static char tx_buffer[TX_SIZE];
static char rx_buffer[RX_SIZE];
static bool adc_ready;

uint32_t board_millis(void) { return tick_ms; }
void board_idle(void) { __WFI(); }
uint32_t board_reset_flags(void) { return reset_flags; }

void SysTick_Handler(void) { ++tick_ms; }

static bool wait_register(volatile uint32_t *reg, uint32_t mask, bool set, uint32_t timeout_ms)
{
    uint32_t start = board_millis();
    do {
        if (((*reg & mask) != 0u) == set) { return true; }
    } while ((uint32_t)(board_millis() - start) < timeout_ms);
    return false;
}

static void gpio_mode(GPIO_TypeDef *port, unsigned pin, uint32_t mode)
{
    port->MODER = (port->MODER & ~(3u << (pin * 2u))) | (mode << (pin * 2u));
    port->PUPDR &= ~(3u << (pin * 2u));
}

void board_safe_outputs(void)
{
    /* Q1/Q4 disable charge/boost; Q2/Q3 hold eFuse EN low; PB9 forces FPWM safe default. */
    GPIOB->BSRR = CONTROL_MASK | ((LED_MASK | PFM_PIN_MASK) << 16);
}

void board_init(void)
{
    unsigned i;
    __disable_irq();
    /* ST SystemInit leaves the reset HSI16 clock; explicitly select undivided HSI. */
    RCC->CR |= RCC_CR_HSION;
    while ((RCC->CR & RCC_CR_HSIRDY) == 0u) { }
    RCC->CR &= ~RCC_CR_HSIDIV;
    RCC->CFGR = 0u;
    SystemCoreClock = 16000000u;
    reset_flags = RCC->CSR;
    RCC->CSR |= RCC_CSR_RMVF;
    RCC->IOPENR |= RCC_IOPENR_GPIOAEN | RCC_IOPENR_GPIOBEN;
    (void)RCC->IOPENR;
    /* Set ODR before changing MODER, to avoid an enabling GPIO glitch. */
    board_safe_outputs();
    for (i = 3u; i <= 9u; ++i) { gpio_mode(GPIOB, i, 1u); }
    for (i = 0u; i <= 7u; ++i) { gpio_mode(GPIOA, i, 3u); }
    gpio_mode(GPIOB, 0u, 3u);
    gpio_mode(GPIOB, 1u, 0u);
    gpio_mode(GPIOB, 2u, 0u);
    gpio_mode(GPIOA, 8u, 0u);
    gpio_mode(GPIOA, 9u, 2u);
    gpio_mode(GPIOA, 10u, 2u);
    GPIOA->AFR[1] = (GPIOA->AFR[1] & ~((15u << 4) | (15u << 8))) | (1u << 4) | (1u << 8);
    RCC->APBENR2 |= RCC_APBENR2_USART1EN | RCC_APBENR2_ADCEN;
    (void)RCC->APBENR2;
    USART1->CR1 = 0u;
    USART1->BRR = (16000000u + 57600u) / 115200u;
    USART1->CR2 = 0u;
    USART1->CR3 = 0u;
    USART1->CR1 = USART_CR1_UE | USART_CR1_TE | USART_CR1_RE | USART_CR1_RXNEIE_RXFNEIE;
    NVIC_SetPriority(USART1_IRQn, 2u);
    NVIC_EnableIRQ(USART1_IRQn);
    (void)SysTick_Config(16000000u / 1000u);
    NVIC_SetPriority(SysTick_IRQn, 1u);
    __enable_irq();
}

bool board_adc_init(void)
{
    uint32_t begin;
    adc_ready = false;
    if ((ADC1->CR & ADC_CR_ADEN) != 0u) {
        ADC1->CR |= ADC_CR_ADDIS;
        if (!wait_register(&ADC1->CR, ADC_CR_ADEN, false, 10u)) { return false; }
    }
    ADC1->CR |= ADC_CR_ADVREGEN;
    ADC1_COMMON->CCR |= ADC_CCR_VREFEN;
    begin = board_millis();
    while ((uint32_t)(board_millis()-begin) < 2u) { } /* At least 1ms, even across a tick boundary. */
    ADC1->CFGR2 = ADC_CFGR2_CKMODE_0 | ADC_CFGR2_LFTRIG; /* 8MHz, rearm for >100us idle. */
    ADC1->CFGR1 = ADC_CFGR1_WAIT; /* 12bit, right aligned, fixed ascending sequence. */
    ADC1->SMPR = ADC_SMPR_SMP1; /* all channels use SMP1, 160.5 cycles. */
    ADC1->ISR = ADC_ISR_CCRDY;
    ADC1->CHSELR = 0x01FFu | (1u << 13); /* IN0..8 and VREFINT13. */
    if (!wait_register(&ADC1->ISR, ADC_ISR_CCRDY, true, 10u)) { return false; }
    ADC1->CR |= ADC_CR_ADCAL;
    if (!wait_register(&ADC1->CR, ADC_CR_ADCAL, false, 10u)) { return false; }
    /* Allow >4 ADC clock cycles between calibration and enabling. */
    for (begin = 0u; begin < 128u; ++begin) { __NOP(); }
    ADC1->ISR = ADC_ISR_ADRDY | ADC_ISR_EOC | ADC_ISR_EOS | ADC_ISR_OVR | ADC_ISR_CCRDY;
    ADC1->CR |= ADC_CR_ADEN;
    if (!wait_register(&ADC1->ISR, ADC_ISR_ADRDY, true, 10u)) { return false; }
    adc_ready = true;
    return true;
}

bool board_adc_read(sc_adc_frame_t *frame)
{
    unsigned i;
    frame->conversion_ok = false;
    frame->captured_ms = board_millis();
    frame->factory_vrefint_cal = *VREFINT_CAL_ADDRESS;
    if (!adc_ready || (ADC1->CR & ADC_CR_ADSTART) != 0u) { return false; }
    ADC1->ISR = ADC_ISR_EOC | ADC_ISR_EOS | ADC_ISR_OVR;
    ADC1->CR |= ADC_CR_ADSTART;
    for (i = 0u; i < SC_ADC_SCAN_CHANNELS; ++i) {
        if (!wait_register(&ADC1->ISR, ADC_ISR_EOC, true, 3u)) {
            ADC1->CR |= ADC_CR_ADSTP;
            adc_ready = false;
            return false;
        }
        frame->count[i] = (uint16_t)ADC1->DR;
        if ((ADC1->ISR & ADC_ISR_OVR) != 0u) { adc_ready = false; return false; }
    }
    if (!wait_register(&ADC1->ISR, ADC_ISR_EOS, true, 3u)) { adc_ready=false; return false; }
    ADC1->ISR = ADC_ISR_EOS;
    frame->captured_ms = board_millis();
    frame->conversion_ok = true;
    return true;
}

void board_read_digital(sc_inputs_t *inputs)
{
    inputs->vin_ok = (GPIOB->IDR & (1u << 1)) != 0u;
    inputs->bus_ov_n = (GPIOB->IDR & (1u << 2)) != 0u;
    inputs->pg_main = (GPIOA->IDR & (1u << 8)) != 0u;
}

void board_apply(const sc_outputs_t *out)
{
    uint32_t mask = 0u;
    if (out->chg_disable) { mask |= 1u << 3; }
    if (out->efuse1_hold_low) { mask |= 1u << 4; }
    if (out->efuse2_hold_low) { mask |= 1u << 5; }
    if (out->boost_disable) { mask |= 1u << 6; }
    if (out->led_backup) { mask |= 1u << 7; }
    if (out->led_fault) { mask |= 1u << 8; }
    GPIOB->BSRR = mask | (((CONTROL_MASK | LED_MASK) & ~mask) << 16);
}

void board_apply_bms(const sc_bms_t *bms)
{
    if (bms != 0 && bms->boost_pfm_mode) {
        GPIOB->BSRR = PFM_PIN_MASK;
    } else {
        GPIOB->BSRR = (PFM_PIN_MASK << 16);
    }
}

bool board_nvm_read(uint32_t *records, uint32_t *last_fault)
{
    const volatile uint32_t *flash = (const volatile uint32_t *)SC_NVM_PAGE_ADDR;
    uint32_t magic = flash[0];
    uint32_t rec = flash[1];
    uint32_t flt = flash[2];
    uint32_t chk = flash[3];
    if (magic == SC_NVM_MAGIC && chk == (magic ^ rec ^ flt)) {
        if (records != 0) { *records = rec; }
        if (last_fault != 0) { *last_fault = flt; }
        return true;
    }
    if (records != 0) { *records = 0u; }
    if (last_fault != 0) { *last_fault = 0u; }
    return false;
}

void board_nvm_save_event(uint32_t records, uint32_t last_fault)
{
#ifndef SC_SIMULATION
    uint32_t spin;
    uint32_t primask = __get_PRIMASK();
    __disable_irq();
    if ((FLASH->CR & FLASH_CR_LOCK) != 0u) {
        FLASH->KEYR = 0x45670123u;
        FLASH->KEYR = 0xCDEF89ABu;
    }
    if ((FLASH->CR & FLASH_CR_LOCK) == 0u) {
        for (spin = 0u; spin < 50000u && (FLASH->SR & FLASH_SR_BSY1) != 0u; ++spin) { }
        FLASH->CR = (FLASH->CR & ~FLASH_CR_PNB) | FLASH_CR_PER | (SC_NVM_PAGE_NUM << FLASH_CR_PNB_Pos);
        FLASH->CR |= FLASH_CR_STRT;
        for (spin = 0u; spin < 50000u && (FLASH->SR & FLASH_SR_BSY1) != 0u; ++spin) { }
        FLASH->CR &= ~(FLASH_CR_PER | FLASH_CR_PNB);
        FLASH->CR |= FLASH_CR_PG;
        *(volatile uint32_t *)(SC_NVM_PAGE_ADDR + 0u) = SC_NVM_MAGIC;
        *(volatile uint32_t *)(SC_NVM_PAGE_ADDR + 4u) = records;
        for (spin = 0u; spin < 50000u && (FLASH->SR & FLASH_SR_BSY1) != 0u; ++spin) { }
        *(volatile uint32_t *)(SC_NVM_PAGE_ADDR + 8u) = last_fault;
        *(volatile uint32_t *)(SC_NVM_PAGE_ADDR + 12u) = SC_NVM_MAGIC ^ records ^ last_fault;
        for (spin = 0u; spin < 50000u && (FLASH->SR & FLASH_SR_BSY1) != 0u; ++spin) { }
        FLASH->CR &= ~FLASH_CR_PG;
        FLASH->CR |= FLASH_CR_LOCK;
    }
    __set_PRIMASK(primask);
#else
    (void)records;
    (void)last_fault;
#endif
}

void board_watchdog_start(void)
{
    IWDG->KR = 0xCCCCu;
    IWDG->KR = 0x5555u;
    IWDG->PR = 4u; /* LSI/64; ~2 seconds, LSI tolerance applies. */
    IWDG->RLR = 999u;
    if (!wait_register(&IWDG->SR, IWDG_SR_PVU | IWDG_SR_RVU | IWDG_SR_WVU, false, 20u)) {
        board_safe_outputs();
        for (;;) { } /* No feeds; reset reason will force a fault on restart. */
    }
    IWDG->KR = 0xAAAAu;
}

void board_watchdog_feed(void) { IWDG->KR = 0xAAAAu; }

void USART1_IRQHandler(void)
{
    uint32_t status = USART1->ISR;
    bool bad=(status & (USART_ISR_ORE | USART_ISR_FE | USART_ISR_NE | USART_ISR_PE)) != 0u;
    if (bad) {
        USART1->ICR = USART_ICR_ORECF | USART_ICR_FECF | USART_ICR_NECF | USART_ICR_PECF;
        ++uart_drops;
        rx_corrupt=true;
    }
    if ((status & USART_ISR_RXNE_RXFNE) != 0u) {
        char c = (char)USART1->RDR;
        uint16_t next = (uint16_t)((rx_head + 1u) % RX_SIZE);
        if (!bad && next != rx_tail) { rx_buffer[rx_head]=c; __DMB(); rx_head=next; }
        else if (next==rx_tail) { ++uart_drops; rx_corrupt=true; }
    }
    if ((status & USART_ISR_TXE_TXFNF) != 0u && (USART1->CR1 & USART_CR1_TXEIE_TXFNFIE) != 0u) {
        if (tx_tail != tx_head) {
            USART1->TDR = (uint8_t)tx_buffer[tx_tail];
            tx_tail = (uint16_t)((tx_tail+1u)%TX_SIZE);
        } else { USART1->CR1 &= ~USART_CR1_TXEIE_TXFNFIE; }
    }
}

void board_uart_write(const char *text)
{
    while (*text != '\0') {
        uint32_t primask = __get_PRIMASK();
        uint16_t next;
        __disable_irq();
        next=(uint16_t)((tx_head+1u)%TX_SIZE);
        if (next != tx_tail) {
            tx_buffer[tx_head]=*text;
            tx_head=next;
            USART1->CR1 |= USART_CR1_TXEIE_TXFNFIE;
        } else { ++uart_drops; }
        __set_PRIMASK(primask);
        ++text;
    }
}

void board_uart_u32(uint32_t value)
{
    char buffer[11];
    unsigned index=10u;
    buffer[index]='\0';
    do { buffer[--index]=(char)('0'+value%10u); value/=10u; } while (value!=0u);
    board_uart_write(&buffer[index]);
}

void board_uart_i32(int32_t value)
{
    if (value<0) { board_uart_write("-"); board_uart_u32((uint32_t)(-(int64_t)value)); }
    else { board_uart_u32((uint32_t)value); }
}

bool board_uart_get(char *ch)
{
    uint32_t primask=__get_PRIMASK();
    __disable_irq();
    if (rx_corrupt) {
        rx_corrupt=false;
        rx_tail=rx_head;
        __set_PRIMASK(primask);
        *ch=0x18; /* Main parser discards the corrupted line until a newline. */
        return true;
    }
    __set_PRIMASK(primask);
    if (rx_tail==rx_head) { return false; }
    __DMB();
    *ch=rx_buffer[rx_tail];
    rx_tail=(uint16_t)((rx_tail+1u)%RX_SIZE);
    return true;
}

uint32_t board_uart_dropped(void) { return uart_drops; }

void HardFault_Handler(void)
{
    board_safe_outputs();
    for (;;) { } /* If already started, independent watchdog resets the MCU. */
}

void NMI_Handler(void)
{
    board_safe_outputs();
    for (;;) { }
}
