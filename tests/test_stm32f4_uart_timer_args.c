// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project

/* eos_stm32f4_uart_init() and eos_stm32f4_timer_init() must refuse a setting
 * their registers cannot hold, and leave the registers alone when they do.
 * The drivers are included with their register bases pointed at arrays. */

#include <stdint.h>
#include <stdio.h>
#include <string.h>

static uint32_t fake_usart[16];
static uint32_t fake_tim[4][32];
static int clock_enables;

void eos_stm32f4_rcc_enable_apb1(uint32_t periph_mask);
void eos_stm32f4_rcc_enable_apb1(uint32_t periph_mask) { (void)periph_mask; clock_enables++; }
void eos_stm32f4_gpio_init(uint8_t port, uint8_t pin, uint8_t mode, uint8_t pull, uint8_t speed);
void eos_stm32f4_gpio_init(uint8_t port, uint8_t pin, uint8_t mode, uint8_t pull, uint8_t speed)
{
    (void)port; (void)pin; (void)mode; (void)pull; (void)speed;
}
void eos_stm32f4_gpio_set_af(uint8_t port, uint8_t pin, uint8_t af);
void eos_stm32f4_gpio_set_af(uint8_t port, uint8_t pin, uint8_t af)
{
    (void)port; (void)pin; (void)af;
}
uint32_t eos_stm32f4_rcc_get_apb1clk(void);
uint32_t eos_stm32f4_rcc_get_apb1clk(void) { return 42000000U; }

#define USART2_BASE fake_usart
#include "../hal/src/hal_stm32f4/hal_stm32f4_uart.c"
#define TIM2_BASE fake_tim[0]
#define TIM3_BASE fake_tim[1]
#define TIM4_BASE fake_tim[2]
#define TIM5_BASE fake_tim[3]
#include "../hal/src/hal_stm32f4/hal_stm32f4_timer.c"

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

static void uart_refused(uint32_t baud)
{
    USART2->BRR = 0x1234;
    USART2->CR1 = 0x5678;
    clock_enables = 0;
    CHECK(eos_stm32f4_uart_init(baud) == -1);
    CHECK(USART2->BRR == 0x1234 && USART2->CR1 == 0x5678 && clock_enables == 0);
}

static void timer_refused(uint8_t idx, uint32_t prescaler, uint32_t period)
{
    memset(fake_tim, 0, sizeof fake_tim);
    clock_enables = 0;
    CHECK(eos_stm32f4_timer_init(idx, prescaler, period) == -1);
    CHECK(clock_enables == 0);
    for (int i = 0; i < 4; i++)
        CHECK(tim_base[i]->PSC == 0 && tim_base[i]->ARR == 0 && tim_base[i]->EGR == 0);
}

int main(void)
{
    uart_refused(0);
    uart_refused(600);              /* BRR would be 70000 */
    uart_refused(2625001);          /* above f_APB1 / 16 */
    CHECK(eos_stm32f4_uart_init(115200) == 0 && USART2->BRR == 365);
    CHECK(eos_stm32f4_uart_init(1200) == 0 && USART2->BRR == 35000);
    CHECK(eos_stm32f4_uart_init(2625000) == 0 && USART2->BRR == 16);

    timer_refused(0, 0, 1000);
    timer_refused(0, 84, 0);
    timer_refused(0, 65537, 1000);
    timer_refused(1, 84, 65537);    /* TIM3: 16-bit ARR */
    timer_refused(2, 84, 65537);    /* TIM4: 16-bit ARR */
    timer_refused(4, 84, 1000);     /* no such timer */
    CHECK(eos_stm32f4_timer_init(0, 8400, 10000) == 0);
    CHECK(tim_base[0]->PSC == 8399 && tim_base[0]->ARR == 9999);
    CHECK(eos_stm32f4_timer_init(1, 65536, 65536) == 0);
    CHECK(tim_base[1]->PSC == 0xFFFF && tim_base[1]->ARR == 0xFFFF);
    CHECK(eos_stm32f4_timer_init(3, 1, 0xFFFFFFFFU) == 0);  /* TIM5: 32-bit */
    CHECK(tim_base[3]->PSC == 0 && tim_base[3]->ARR == 0xFFFFFFFEU);

    printf("%s\n", fails ? "FAILED" : "PASSED");
    return fails != 0;
}
