// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project

/*
 * GPS NMEA unification test (PR-EOS-9 remainder).
 *
 * Including both public GPS headers — services/gps/include/eos/gps_nmea.h
 * and drivers/include/eos/gps_nmea.h — used to be a redefinition error:
 * each defined its own incompatible eos_gps_data_t. Both now share the
 * single definition, so this translation unit includes both and drives
 * eos_gps_parse_gga and eos_gps_parse_gprmc through the same struct.
 */

#include <stdio.h>
#include <math.h>
#include <assert.h>
#include <stdbool.h>
#include "eos/gps_nmea.h"
#include "../drivers/include/eos/gps_nmea.h"

static void test_gga_valid_fix(void) {
    const char *nmea =
        "$GPGGA,123519,4807.038,N,01131.000,E,1,08,0.9,545.4,M,46.9,M,,*47";
    eos_gps_data_t data = {0};

    assert(eos_gps_parse_gga(nmea, &data) == 0);
    assert(data.fix_valid);
    assert(fabs(data.latitude - 48.1173) < 0.01);
    assert(fabs(data.longitude - 11.5167) < 0.01);
    assert(fabs(data.altitude - 545.4f) < 0.01f);
    assert(data.satellites == 8);
    assert(data.speed_knots == 0.0f);
    printf("[PASS] gps gga valid fix\n");
}

static void test_gga_invalid_fix(void) {
    const char *nmea =
        "$GPGGA,123519,4807.038,N,01131.000,E,0,00,0.9,545.4,M,46.9,M,,*47";
    eos_gps_data_t data = {0};

    assert(eos_gps_parse_gga(nmea, &data) == 0);
    assert(!data.fix_valid);
    assert(data.satellites == 0);
    printf("[PASS] gps gga invalid fix\n");
}

static void test_gga_rejects_wrong_sentence(void) {
    eos_gps_data_t data = {0};
    assert(eos_gps_parse_gga("$GPRMC,092750.000,A,3746.4949,N", &data) == -2);
    printf("[PASS] gps gga rejects non-GPGGA sentence\n");
}

static void test_gga_rejects_null_args(void) {
    eos_gps_data_t data = {0};
    assert(eos_gps_parse_gga(NULL, &data) == -1);
    assert(eos_gps_parse_gga("$GPGGA,123519,4807.038,N", NULL) == -1);
    printf("[PASS] gps gga rejects null args\n");
}

static void test_gga_rejects_short_sentence(void) {
    eos_gps_data_t data = {0};
    assert(eos_gps_parse_gga("$GPGGA,123519,4807.038,N", &data) == -3);
    printf("[PASS] gps gga rejects short sentence\n");
}

static void test_both_parsers_share_one_struct(void) {
    /* One eos_gps_data_t serves both sentences: GPRMC fills speed,
     * GPGGA fills satellites/altitude. If the headers still defined
     * two types this would not compile. */
    const char *rmc =
        "$GPRMC,092750.000,A,3746.4949,N,12225.1644,W,0.00,0.00,270526,,,A*7B";
    const char *gga =
        "$GPGGA,123519,3746.4949,N,12225.1644,W,1,08,0.9,545.4,M,46.9,M,,*47";
    eos_gps_data_t data = {0};

    assert(eos_gps_parse_gprmc(rmc, &data) == 0);
    assert(data.fix_valid);
    assert(fabs(data.latitude - 37.7749) < 0.01);
    assert(fabs(data.longitude - (-122.4194)) < 0.01);

    assert(eos_gps_parse_gga(gga, &data) == 0);
    assert(data.fix_valid);
    assert(data.satellites == 8);
    assert(fabs(data.altitude - 545.4f) < 0.01f);
    printf("[PASS] gps gga and gprmc share one struct\n");
}

int main(void) {
    test_gga_valid_fix();
    test_gga_invalid_fix();
    test_gga_rejects_wrong_sentence();
    test_gga_rejects_null_args();
    test_gga_rejects_short_sentence();
    test_both_parsers_share_one_struct();
    printf("All GPS NMEA unification tests passed.\n");
    return 0;
}
