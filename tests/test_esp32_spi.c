// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project

/**
 * @file test_esp32_spi.c
 * @brief ESP32 SPI master (hal/src/hal_esp32/hal_esp32_spi.c) on fake registers
 *
 * A transfer whose peripheral never clears CMD_USR times out in spi_chunk()
 * and returns -1, leaving CMD_USR set. esp32_spi_deinit() then waited for
 * CMD_USR with no bound, so the deinit -- and esp32_spi_init(), which
 * deinitialises a ready port first -- never returned: one stuck transaction
 * made the port impossible to release or set up again.
 *
 * The fake registers are plain memory, so a CMD_USR written by the driver
 * stays set, as on a stuck peripheral. Each register access is counted and
 * the suite aborts after far more of them than any bounded path makes, so
 * the old unbounded wait fails the test instead of hanging it.
 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* 0x3FF64000 .. 0x3FF65FFF covers SPI2 and SPI3. */
static uint32_t fake_spi[0x2000 / 4];
static uint32_t fake_unmodelled_reg;
static unsigned long fake_accesses;

static uint32_t *fake_reg(uint32_t addr)
{
    if (++fake_accesses > 50000000UL) {
        printf("[FAIL] register polled without end (unbounded wait)\n");
        exit(1);
    }
    uint32_t i = (addr - 0x3FF64000U) / 4U;
    return i < sizeof fake_spi / sizeof fake_spi[0] ? &fake_spi[i]
                                                    : &fake_unmodelled_reg;
}

#define ESP32_REG32(addr) (*fake_reg(addr))
#define EOS_ESP32_CPU_MHZ 240U
#include "../hal/src/hal_esp32/hal_esp32_spi.c"

/* ---- Stubs for the backend and board calls hal_esp32_spi.c makes ---- */

static uint32_t fake_ccount;

uint32_t eos_esp32_ccount(void) { return fake_ccount += 100000U; }
bool esp32_pin_usable(uint16_t pin) { return pin < 34U; }
int esp32_pin_route_output(uint16_t pin, uint32_t signal) { (void)pin; (void)signal; return 0; }
int esp32_pin_route_input(uint16_t pin, uint32_t signal) { (void)pin; (void)signal; return 0; }
int esp32_gpio_configure(const eos_gpio_config_t *cfg) { (void)cfg; return 0; }
void esp32_gpio_set(uint16_t pin, bool value) { (void)pin; (void)value; }

static int tests_passed = 0;

#define CHECK(cond) do { \
    if (!(cond)) { \
        printf("[FAIL] %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        exit(1); \
    } \
} while (0)

static const eos_spi_config_t s_cfg = {
    .port = 2, .clock_hz = 1000000U, .mode = EOS_SPI_MODE_0,
    .bits_per_word = 8, .cs_pin = EOS_ESP32_SPI_NO_CS,
};

static void reset_fakes(void)
{
    memset(fake_spi, 0, sizeof fake_spi);
    memset(s_spi, 0, sizeof s_spi);
    fake_accesses = 0;
}

/* The peripheral never finishes: CMD_USR stays set after the driver sets it. */
static int stuck_transfer(void)
{
    uint8_t tx[4] = { 1, 2, 3, 4 }, rx[4];
    return esp32_spi_transfer(2, tx, rx, sizeof tx);
}

static void test_deinit_after_timed_out_transfer_returns(void)
{
    reset_fakes();
    CHECK(esp32_spi_init(&s_cfg) == 0);
    CHECK(stuck_transfer() == -1);
    esp32_spi_deinit(2);
    CHECK(eos_esp32_spi_get_hz(2) == 0U);   /* the port is released */
    printf("[PASS] deinit returns after a transfer timed out\n");
    tests_passed++;
}

static void test_reinit_after_timed_out_transfer_succeeds(void)
{
    reset_fakes();
    CHECK(esp32_spi_init(&s_cfg) == 0);
    CHECK(stuck_transfer() == -1);
    /* esp32_spi_init() deinitialises the ready port first. */
    CHECK(esp32_spi_init(&s_cfg) == 0);
    CHECK(eos_esp32_spi_get_hz(2) != 0U);
    printf("[PASS] re-init succeeds after a transfer timed out\n");
    tests_passed++;
}

/* A transfer that completes leaves nothing to wait for. */
static void test_deinit_idle_port(void)
{
    reset_fakes();
    CHECK(esp32_spi_init(&s_cfg) == 0);
    esp32_spi_deinit(2);
    CHECK(eos_esp32_spi_get_hz(2) == 0U);
    printf("[PASS] deinit of an idle port\n");
    tests_passed++;
}

int main(void)
{
    printf("=== EoS ESP32 SPI Tests ===\n");
    test_deinit_idle_port();
    test_deinit_after_timed_out_transfer_returns();
    test_reinit_after_timed_out_transfer_succeeds();
    printf("=== ALL ESP32 SPI TESTS PASSED (%d/3) ===\n", tests_passed);
    return 0;
}
