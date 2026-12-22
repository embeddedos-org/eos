// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/**
 * @file test_hal.c
 * @brief Unit tests for EoS Hardware Abstraction Layer
 */

#include <eos/hal.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

static int tests_run = 0;
static int tests_passed = 0;

#define TEST(name) \
    static void name(void); \
    static void run_##name(void) { \
        printf("  %-50s ", #name); \
        name(); \
        tests_passed++; \
        printf("[PASS]\n"); \
    } \
    static void name(void)

#define ASSERT(cond) do { \
    if (!(cond)) { \
        printf("[FAIL] %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        exit(1); \
    } \
} while(0)

/* Mock backend for testing */
static int mock_init_called = 0;
static int mock_deinit_called = 0;
static bool mock_gpio_state[256];

static int mock_init(void) { mock_init_called++; return 0; }
static void mock_deinit(void) { mock_deinit_called++; }
static void mock_delay(uint32_t ms) { (void)ms; }
static uint32_t mock_ticks = 0;
static uint32_t mock_get_tick(void) { return mock_ticks++; }

static int mock_gpio_init(const eos_gpio_config_t *cfg) {
    if (!cfg) return -1;
    if (cfg->pin >= 256) return -1;
    mock_gpio_state[cfg->pin] = false;
    return 0;
}
static void mock_gpio_deinit(uint16_t pin) { (void)pin; }
static void mock_gpio_write(uint16_t pin, bool val) { if (pin < 256) mock_gpio_state[pin] = val; }
static bool mock_gpio_read(uint16_t pin) { return (pin < 256) ? mock_gpio_state[pin] : false; }
static void mock_gpio_toggle(uint16_t pin) { if (pin < 256) mock_gpio_state[pin] = !mock_gpio_state[pin]; }
static int mock_gpio_set_irq(uint16_t pin, eos_gpio_edge_t e, eos_gpio_callback_t cb, void *ctx)
{ (void)pin; (void)e; (void)cb; (void)ctx; return 0; }

static int mock_uart_init(const eos_uart_config_t *c) { (void)c; return 0; }
static void mock_uart_deinit(uint8_t p) { (void)p; }
static int mock_uart_write(uint8_t p, const uint8_t *d, size_t l) { (void)p; (void)d; (void)l; return 0; }
static int mock_uart_read(uint8_t p, uint8_t *d, size_t l, uint32_t t) { (void)p; (void)d; (void)l; (void)t; return 0; }

static int mock_spi_init(const eos_spi_config_t *c) { (void)c; return 0; }
static void mock_spi_deinit(uint8_t p) { (void)p; }
static int mock_spi_transfer(uint8_t p, const uint8_t *tx, uint8_t *rx, size_t l) { (void)p; (void)tx; (void)rx; (void)l; return 0; }

static int mock_i2c_init(const eos_i2c_config_t *c) { (void)c; return 0; }
static void mock_i2c_deinit(uint8_t p) { (void)p; }
/* The I2C mock records each transaction so the register helpers can be
 * checked against the bytes that would reach the bus. */
static uint8_t  mock_i2c_wbuf[128];
static size_t   mock_i2c_wlen;
static uint16_t mock_i2c_waddr;
static int      mock_i2c_writes, mock_i2c_reads;
static int mock_i2c_write(uint8_t p, uint16_t a, const uint8_t *d, size_t l) {
    (void)p;
    mock_i2c_writes++;
    mock_i2c_waddr = a;
    mock_i2c_wlen = l < sizeof(mock_i2c_wbuf) ? l : sizeof(mock_i2c_wbuf);
    memcpy(mock_i2c_wbuf, d, mock_i2c_wlen);
    return (int)l;
}
static int mock_i2c_read(uint8_t p, uint16_t a, uint8_t *d, size_t l) {
    (void)p; (void)a;
    mock_i2c_reads++;
    for (size_t i = 0; i < l; i++) d[i] = (uint8_t)(0xA0 + i);
    return (int)l;
}

static int mock_timer_init(const eos_timer_config_t *c) { (void)c; return 0; }
static void mock_timer_deinit(uint8_t id) { (void)id; }
static int mock_timer_start(uint8_t id) { (void)id; return 0; }
static int mock_timer_stop(uint8_t id) { (void)id; return 0; }

static void mock_irq_disable(void) {}
static void mock_irq_enable(void) {}

static const eos_hal_backend_t mock_backend = {
    .name = "mock", .init = mock_init, .deinit = mock_deinit,
    .delay_ms = mock_delay, .get_tick_ms = mock_get_tick,
    .gpio_init = mock_gpio_init, .gpio_deinit = mock_gpio_deinit,
    .gpio_write = mock_gpio_write, .gpio_read = mock_gpio_read,
    .gpio_toggle = mock_gpio_toggle, .gpio_set_irq = mock_gpio_set_irq,
    .uart_init = mock_uart_init, .uart_deinit = mock_uart_deinit,
    .uart_write = mock_uart_write, .uart_read = mock_uart_read,
    .spi_init = mock_spi_init, .spi_deinit = mock_spi_deinit,
    .spi_transfer = mock_spi_transfer,
    .i2c_init = mock_i2c_init, .i2c_deinit = mock_i2c_deinit,
    .i2c_write = mock_i2c_write, .i2c_read = mock_i2c_read,
    .timer_init = mock_timer_init, .timer_deinit = mock_timer_deinit,
    .timer_start = mock_timer_start, .timer_stop = mock_timer_stop,
    .irq_disable = mock_irq_disable, .irq_enable = mock_irq_enable,
};

static void setup(void) {
    mock_init_called = 0;
    mock_deinit_called = 0;
    mock_ticks = 0;
    memset(mock_gpio_state, 0, sizeof(mock_gpio_state));
    eos_hal_register_backend(&mock_backend);
}

TEST(test_init_deinit) {
    setup();
    ASSERT(eos_hal_init() == 0);
    ASSERT(mock_init_called == 1);
    eos_hal_deinit();
    ASSERT(mock_deinit_called == 1);
}

TEST(test_gpio_write_read) {
    setup();
    eos_hal_init();
    eos_gpio_config_t cfg = { .pin = 13, .mode = EOS_GPIO_OUTPUT };
    ASSERT(eos_gpio_init(&cfg) == 0);
    ASSERT(eos_gpio_read(13) == false);
    eos_gpio_write(13, true);
    ASSERT(eos_gpio_read(13) == true);
    eos_gpio_write(13, false);
    ASSERT(eos_gpio_read(13) == false);
}

TEST(test_gpio_toggle) {
    setup();
    eos_hal_init();
    eos_gpio_config_t cfg = { .pin = 5, .mode = EOS_GPIO_OUTPUT };
    eos_gpio_init(&cfg);
    ASSERT(eos_gpio_read(5) == false);
    eos_gpio_toggle(5);
    ASSERT(eos_gpio_read(5) == true);
    eos_gpio_toggle(5);
    ASSERT(eos_gpio_read(5) == false);
}

TEST(test_tick_counter) {
    setup();
    eos_hal_init();
    uint32_t t1 = eos_get_tick_ms();
    uint32_t t2 = eos_get_tick_ms();
    ASSERT(t2 > t1);
}

/* The register helpers are the usual way to talk to a sensor (the
 * ble-sensor example reads its temperature with eos_i2c_read_reg()). They
 * used to return -1 without touching the bus, whatever the backend. */
TEST(test_i2c_register_helpers) {
    setup();
    eos_hal_init();
    mock_i2c_writes = mock_i2c_reads = 0;

    const uint8_t val[3] = { 0x11, 0x22, 0x33 };
    ASSERT(eos_i2c_write_reg(0, 0x48, 0x05, val, sizeof(val)) == 3);
    ASSERT(mock_i2c_writes == 1);          /* one transaction: reg then data */
    ASSERT(mock_i2c_waddr == 0x48);
    ASSERT(mock_i2c_wlen == 4);
    ASSERT(mock_i2c_wbuf[0] == 0x05 && mock_i2c_wbuf[1] == 0x11 &&
           mock_i2c_wbuf[2] == 0x22 && mock_i2c_wbuf[3] == 0x33);

    uint8_t got[2] = { 0, 0 };
    ASSERT(eos_i2c_read_reg(0, 0x48, 0x00, got, sizeof(got)) == 2);
    ASSERT(mock_i2c_writes == 2 && mock_i2c_wlen == 1 && mock_i2c_wbuf[0] == 0x00);
    ASSERT(mock_i2c_reads == 1);
    ASSERT(got[0] == 0xA0 && got[1] == 0xA1);

    /* Bad arguments never reach the bus. */
    ASSERT(eos_i2c_write_reg(0, 0x48, 0x05, NULL, 1) == -1);
    ASSERT(eos_i2c_read_reg(0, 0x48, 0x05, NULL, 1) == -1);
    uint8_t big[EOS_I2C_REG_XFER_MAX + 1] = { 0 };
    ASSERT(eos_i2c_write_reg(0, 0x48, 0x05, big, sizeof(big)) == -1);
    ASSERT(mock_i2c_writes == 2 && mock_i2c_reads == 1);
}

TEST(test_no_backend) {
    eos_hal_register_backend(NULL);
    ASSERT(eos_hal_init() == -1);
    ASSERT(eos_gpio_read(0) == false);
    ASSERT(eos_get_tick_ms() == 0);
}


/* ── Platform backend selection ───────────────────────────────────────────
 *
 * hal.h promises initialisation "for the current platform". It used to return
 * -1 unless the application had already called eos_hal_register_backend()
 * itself — which nothing in the tree, none of the examples and none of the
 * scaffolded templates did. Every HAL call on a host build silently did
 * nothing, and the generated hello-world produced no output.
 */

static int g_custom_init_calls;

static int custom_init(void) { g_custom_init_calls++; return 0; }

static const eos_hal_backend_t custom_backend = {
    .name = "custom",
    .init = custom_init,
};

TEST(test_init_selects_the_platform_backend) {
    /* A program that has registered nothing still gets a working HAL. */
    ASSERT(eos_hal_init() == 0);
    eos_hal_deinit();
}

TEST(test_tick_source_advances) {
    /* The one facility every platform must provide. A backend that was never
     * selected reports 0 forever, which reads as a stopped clock rather than
     * as a missing backend. */
    ASSERT(eos_hal_init() == 0);
    uint32_t before = eos_get_tick_ms();
    eos_delay_ms(20);
    ASSERT(eos_get_tick_ms() >= before + 10);
    eos_hal_deinit();
}

TEST(test_an_application_backend_is_not_overridden) {
    /* The default fills an empty slot; it does not outrank a choice. */
    g_custom_init_calls = 0;
    eos_hal_register_backend(&custom_backend);
    ASSERT(eos_hal_init() == 0);
    ASSERT(g_custom_init_calls == 1);
    eos_hal_register_backend(NULL);
}

int main(void) {
    printf("=== EoS: HAL Unit Tests ===\n\n");
    /* These two must come first. Every later test calls setup(), which
     * registers a mock backend; run after it, they would exercise the mock
     * and quietly stop testing platform selection at all. */
    run_test_init_selects_the_platform_backend();
    run_test_tick_source_advances();

    run_test_init_deinit();
    run_test_gpio_write_read();
    run_test_gpio_toggle();
    run_test_tick_counter();
    run_test_an_application_backend_is_not_overridden();
    run_test_i2c_register_helpers();
    run_test_no_backend();
    tests_run = 9;
    printf("\n%d/%d tests passed\n", tests_passed, tests_run);
    return (tests_passed == tests_run) ? 0 : 1;
}
