#include "amr_bt.h"

#include "stm32f4xx.h"

#include <stddef.h>
#include <string.h>

#define BT_BAUD 9600u
#define BT_RING 256u
#define BT_TX_RING 1024u

static char ring[BT_RING];
static volatile unsigned head;
static volatile unsigned tail;
static volatile bool lidar_cut_requested;
static char tx_ring[BT_TX_RING];
static volatile unsigned tx_head;
static volatile unsigned tx_tail;
static char line[48];
static unsigned line_len;
static bool mirror_on;
static AmrBtCommand pending;
static float pending_x;
static float pending_y;
static float pending_z;
static void (*estop_isr_hook)(void);

void amr_bt_set_estop_isr_hook(void (*hook)(void))
{
    estop_isr_hook = hook;
}

static void receive_byte(char c, uint32_t status)
{
    unsigned next = (head + 1u) % BT_RING;

    /* Fault injection bypasses the command queue, including when it is full. */
    if (c == '!' && !(status & (USART_SR_FE | USART_SR_NE | USART_SR_PE))) {
        lidar_cut_requested = true;
        if (estop_isr_hook) estop_isr_hook();
    } else if (next != tail) {
        ring[head] = c;
        head = next;
    }
}

static void usart3_init(void)
{
    RCC->AHB1ENR |= RCC_AHB1ENR_GPIOBEN | RCC_AHB1ENR_GPIOCEN;
    RCC->APB1ENR |= RCC_APB1ENR_USART3EN;

    /* PB10 alternate function 7 (USART3_TX). */
    GPIOB->MODER = (GPIOB->MODER & ~(3u << (10 * 2))) | (2u << (10 * 2));
    GPIOB->AFR[1] = (GPIOB->AFR[1] & ~(0xFu << ((10 - 8) * 4))) | (7u << ((10 - 8) * 4));

    /* PC11 alternate function 7 (USART3_RX). */
    GPIOC->MODER = (GPIOC->MODER & ~(3u << (11 * 2))) | (2u << (11 * 2));
    GPIOC->AFR[1] = (GPIOC->AFR[1] & ~(0xFu << ((11 - 8) * 4))) | (7u << ((11 - 8) * 4));
    GPIOC->PUPDR = (GPIOC->PUPDR & ~(3u << (11 * 2))) | (1u << (11 * 2));

    /* 16 MHz APB1, oversampling by 16: BRR = fCK / baud. */
    USART3->BRR = (16000000u + BT_BAUD / 2u) / BT_BAUD;
    USART3->CR1 = USART_CR1_UE | USART_CR1_TE | USART_CR1_RE | USART_CR1_RXNEIE;
    NVIC_SetPriority(USART3_IRQn, 6);
    NVIC_EnableIRQ(USART3_IRQn);
}

void USART3_IRQHandler(void)
{
    uint32_t status = USART3->SR;

    if (status & USART_SR_RXNE) {
        receive_byte((char)(USART3->DR & 0xFFu), status);
    }
    if (status & (USART_SR_ORE | USART_SR_FE | USART_SR_NE)) {
        (void)USART3->DR;
    }
    if ((USART3->CR1 & USART_CR1_TXEIE) && (status & USART_SR_TXE)) {
        if (tx_tail != tx_head) {
            USART3->DR = (uint8_t)tx_ring[tx_tail];
            tx_tail = (tx_tail + 1u) % BT_TX_RING;
        } else {
            USART3->CR1 &= ~USART_CR1_TXEIE;
        }
    }
}

void amr_bt_write_async(const char *text)
{
    uint32_t mask = __get_PRIMASK();

    __disable_irq();
    while (*text) {
        unsigned next = (tx_head + 1u) % BT_TX_RING;
        if (next == tx_tail) break;
        tx_ring[tx_head] = *text++;
        tx_head = next;
    }
    USART3->CR1 |= USART_CR1_TXEIE;
    __set_PRIMASK(mask);
}

unsigned amr_bt_tx_free(void)
{
    uint32_t mask = __get_PRIMASK();
    unsigned used;

    __disable_irq();
    used = (tx_head + BT_TX_RING - tx_tail) % BT_TX_RING;
    __set_PRIMASK(mask);

    return BT_TX_RING - 1u - used;
}

void amr_cmd_init_vcp(void)
{
    RCC->AHB1ENR |= RCC_AHB1ENR_GPIOAEN;
    RCC->APB1ENR |= RCC_APB1ENR_USART2EN;

    /* PA3 = USART2_RX, alternate function 7, pulled up. */
    GPIOA->MODER = (GPIOA->MODER & ~(3u << (3 * 2))) | (2u << (3 * 2));
    GPIOA->AFR[0] = (GPIOA->AFR[0] & ~(0xFu << (3 * 4))) | (7u << (3 * 4));
    GPIOA->PUPDR = (GPIOA->PUPDR & ~(3u << (3 * 2))) | (1u << (3 * 2));

    USART2->CR1 |= USART_CR1_RE | USART_CR1_RXNEIE;
    NVIC_SetPriority(USART2_IRQn, 6);
    NVIC_EnableIRQ(USART2_IRQn);
}

void USART2_IRQHandler(void)
{
    uint32_t status = USART2->SR;

    if (status & USART_SR_RXNE) {
        receive_byte((char)(USART2->DR & 0xFFu), status);
    }
    if (status & (USART_SR_ORE | USART_SR_FE | USART_SR_NE)) {
        (void)USART2->DR;
    }
}

void amr_bt_init(void)
{
    head = 0;
    tail = 0;
    line_len = 0;
    pending = AMR_BT_NONE;
    mirror_on = true;
    usart3_init();
}

void amr_bt_write(const char *text)
{
    while (*text) {
        while (!(USART3->SR & USART_SR_TXE)) { __NOP(); }
        USART3->DR = (uint8_t)*text++;
    }
}

void amr_bt_set_mirror(bool on) { mirror_on = on; }
bool amr_bt_mirror(void) { return mirror_on; }

static bool parse_float(const char *s, float *out, const char **endp)
{
    bool neg = false;
    bool any = false;
    float val = 0.0f;
    float scale = 0.1f;

    while (*s == ' ' || *s == ',') ++s;
    if (*s == '-') {
        neg = true;
        ++s;
    } else if (*s == '+') {
        ++s;
    }
    while (*s >= '0' && *s <= '9') {
        val = val * 10.0f + (float)(*s++ - '0');
        any = true;
    }
    if (*s == '.') {
        ++s;
        while (*s >= '0' && *s <= '9') {
            val += (float)(*s++ - '0') * scale;
            scale *= 0.1f;
            any = true;
        }
    }
    if (!any) return false;
    *out = neg ? -val : val;
    if (endp) *endp = s;
    return true;
}

static bool parse_pair(const char *text, float *x, float *y)
{
    const char *end = NULL;
    float vx;
    float vy;
    if (!parse_float(text, &vx, &end)) return false;
    if (!parse_float(end, &vy, NULL)) return false;
    *x = vx;
    *y = vy;
    return true;
}

static void handle_line(const char *text)
{
    while (*text == ' ') ++text;

    if (text[0] == 'G' || text[0] == 'g') {
        pending = AMR_BT_GO;
    } else if (text[0] == 'X' || text[0] == 'x') {
        pending = AMR_BT_STOP;
    } else if (text[0] == 'R' || text[0] == 'r') {
        pending = AMR_BT_RESET;
    } else if (text[0] == 'S' || text[0] == 's') {
        const char *end = NULL;
        float vx, vy, vz = 0.0f;
        if (parse_float(text + 1, &vx, &end) && parse_float(end, &vy, &end)) {
            (void)parse_float(end, &vz, NULL);
            pending_x = vx;
            pending_y = vy;
            pending_z = vz;
            pending = AMR_BT_SET_START;
        }
    } else if ((text[0] == 'E' || text[0] == 'e') && parse_pair(text + 1, &pending_x, &pending_y)) {
        pending = AMR_BT_SET_GOAL;
    } else if (text[0] == 'F' || text[0] == 'f') {
        float v;
        if (parse_float(text + 1, &v, NULL)) {
            pending_x = v;
            pending = AMR_BT_FORWARD;
        }
    } else if (text[0] == 'T' || text[0] == 't') {
        float v;
        if (parse_float(text + 1, &v, NULL)) {
            pending_x = v;
            pending = AMR_BT_TURN;
        }
    } else if ((text[0] == 'A' || text[0] == 'a') && (text[1] == 'L' || text[1] == 'l' || text[1] == 'R' || text[1] == 'r')) {
        float v;
        if (parse_float(text + 2, &v, NULL)) {
            pending_x = v;
            pending_y = (text[1] == 'L' || text[1] == 'l') ? 90.0f : -90.0f;
            pending = AMR_BT_COURSE;
        }
    } else if ((text[0] == 'A' || text[0] == 'a') && parse_pair(text + 1, &pending_x, &pending_y)) {
        pending = AMR_BT_COURSE;
    } else if (text[0] == 'V' || text[0] == 'v') {
        pending = AMR_BT_VIEW;
    } else if (text[0] == 'M' || text[0] == 'm') {
        mirror_on = !mirror_on;
    } else if (text[0] == 'C' || text[0] == 'c') {
        pending = AMR_BT_CAL;
    } else if ((text[0] == 'P' || text[0] == 'p') && parse_pair(text + 1, &pending_x, &pending_y)) {
        pending = AMR_BT_PULSE;
    } else if (text[0] == 'J' && text[1] == '\0') {
        pending = AMR_BT_LIDAR_RESTORE;
    } else if (text[0] == 'Y' && text[1] >= '0' && text[1] <= '2' && text[2] == '\0') {
        pending_x = (float)(text[1] - '0');
        pending = AMR_BT_KNOB_BENCH;
    } else if (text[0] == 'K' || text[0] == 'k') {
        pending = AMR_BT_KNOB;
    } else if (text[0] == 'D' || text[0] == 'd') {
        pending = AMR_BT_DUMP;
    } else if (text[0] == 'B' || text[0] == 'b') {
        pending = AMR_BT_MAPBT;
    } else if ((text[0] == 'I' || text[0] == 'i') && text[1] == '\0') {
        pending = AMR_BT_RTOS_INFO;
    } else if (text[0] == '?') {
        amr_bt_write_async("OK\r\n");
    }
}

bool amr_bt_take_lidar_cut(void)
{
    uint32_t mask = __get_PRIMASK();
    bool requested;

    __disable_irq();
    requested = lidar_cut_requested;
    lidar_cut_requested = false;
    __set_PRIMASK(mask);
    return requested;
}

AmrBtCommand amr_bt_poll(float *x, float *y, float *z)
{
    while (tail != head) {
        char c = ring[tail];
        tail = (tail + 1u) % BT_RING;
        if (c == '\r') {
            continue;
        }
        if (c == '\n') {
            line[line_len] = 0;
            if (line_len) handle_line(line);
            line_len = 0;
            if (pending != AMR_BT_NONE) {
                AmrBtCommand out = pending;
                pending = AMR_BT_NONE;
                *x = pending_x;
                *y = pending_y;
                if (z) *z = pending_z;
                pending_z = 0.0f;
                return out;
            }
            continue;
        }
        if (line_len + 1u < sizeof line) {
            line[line_len++] = c;
        } else {
            line_len = 0;
        }
    }
    return AMR_BT_NONE;
}
