// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project

/*
 * GPS NMEA unification test (PR-EOS-9 remainder).
 *
 * Including both public GPS headers — services/gps/include/eos/gps_nmea.h
 * and drivers/include/eos/gps_nmea.h — used to be a redefinition error:
 * each defined its own incompatible eos_gps_data_t. The single
 * definition now lives in include/eos/gps_data.h, which both headers
 * include downward, so this translation unit includes both and drives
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

static void test_gga_rejects_out_of_range_coordinates(void) {
    /* 95 deg latitude, 181 deg longitude, minutes >= 60, NaN, and a
     * value whose degree part does not fit in an int (converting it
     * was undefined behaviour) are not a fix, whatever the quality
     * field says. Missing coordinates with a valid quality are not
     * a fix either, and quality 6 (estimated/dead-reckoning) is not
     * a fix. */
    const char *bad[] = {
        "$GPGGA,123519,9500.0000,N,01131.000,E,1,08,0.9,545.4,M,46.9,M,,*47",
        "$GPGGA,123519,4807.038,N,18100.0000,E,1,08,0.9,545.4,M,46.9,M,,*47",
        "$GPGGA,123519,4860.000,N,01131.000,E,1,08,0.9,545.4,M,46.9,M,,*47",
        "$GPGGA,123519,4807.038,N,01160.000,E,1,08,0.9,545.4,M,46.9,M,,*47",
        "$GPGGA,123519,1e20,N,01131.000,E,1,08,0.9,545.4,M,46.9,M,,*47",
        "$GPGGA,123519,4807.038,N,1e20,E,1,08,0.9,545.4,M,46.9,M,,*47",
        "$GPGGA,123519,nan,N,01131.000,E,1,08,0.9,545.4,M,46.9,M,,*47",
        "$GPGGA,123519,,N,,E,1,08,0.9,545.4,M,46.9,M,,*47",
        "$GPGGA,123519,4807.038,N,01131.000,E,6,08,0.9,545.4,M,46.9,M,,*47",
    };
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
        eos_gps_data_t data = {0};
        data.latitude = 12.5;
        data.longitude = -34.5;
        assert(eos_gps_parse_gga(bad[i], &data) == 0);
        assert(!data.fix_valid);
        if (i < 8) {
            /* Rejected coordinates never overwrite the stored ones. */
            assert(data.latitude == 12.5);
            assert(data.longitude == -34.5);
        }
    }
    printf("[PASS] gps gga rejects out-of-range coordinates\n");
}

static void test_gprmc_rejects_out_of_range_coordinates(void) {
    /* Same shared range helper as GPGGA: 95 deg latitude, 181 deg
     * longitude, minutes >= 60, and 1e20 are not an active fix. */
    const char *bad[] = {
        "$GPRMC,092750.000,A,9500.0000,N,12225.1644,W,0.00",
        "$GPRMC,092750.000,A,3746.4949,N,18100.0000,W,0.00",
        "$GPRMC,092750.000,A,3760.0000,N,12225.1644,W,0.00",
        "$GPRMC,092750.000,A,1e20,N,12225.1644,W,0.00",
        "$GPRMC,092750.000,A,nan,N,12225.1644,W,0.00",
    };
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
        eos_gps_data_t data = {0};
        assert(eos_gps_parse_gprmc(bad[i], &data) == 0);
        assert(!data.fix_valid);
    }
    printf("[PASS] gps gprmc rejects out-of-range coordinates\n");
}

static void test_coordinate_tokens(void) {
    /* Checksum-correct sentences. A numeric prefix is not a coordinate. */
    static const struct {
        const char *gga;
        const char *rmc;
    } bad[] = {
        {"$GPGGA,092750,bad,N,12225.164,W,1,08,0.9,10.0,M,0.0,M,,*25",
         "$GPRMC,092750,A,bad,N,12225.164,W,1.5,0.0,270526,,,A*17"},
        {"$GPGGA,092750,3746.494,N,12225.164x,W,1,08,0.9,10.0,M,0.0,M,,*2B",
         "$GPRMC,092750,A,3746.494,N,12225.164x,W,1.5,0.0,270526,,,A*19"},
        {"$GPGGA,092750,3746.49.4,N,12225.164,W,1,08,0.9,10.0,M,0.0,M,,*7D",
         "$GPRMC,092750,A,3746.49.4,N,12225.164,W,1.5,0.0,270526,,,A*4F"},
        {"$GPGGA,092750,3746.494,N,1e3,W,1,08,0.9,10.0,M,0.0,M,,*1F",
         "$GPRMC,092750,A,3746.494,N,1e3,W,1.5,0.0,270526,,,A*2D"},
        {"$GPGGA,092750,9000.0000000000001,N,12225.164,W,1,08,0.9,10.0,M,0.0,M,,*54",
         "$GPRMC,092750,A,3746.494,N,18000.0000000000001,W,1.5,0.0,270526,,,A*6C"},
        {"$GPGGA,092750,1299.9999999999999,N,12225.164,W,1,08,0.9,10.0,M,0.0,M,,*56",
         "$GPRMC,092750,A,3746.494,N,01299.9999999999999,W,1.5,0.0,270526,,,A*6E"},
    };
    eos_gps_data_t data = {0};
    data.latitude = 12.5;
    data.longitude = -34.5;
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
        data.fix_valid = true;
        assert(eos_gps_parse_gga(bad[i].gga, &data) == 0);
        assert(!data.fix_valid);
        assert(data.latitude == 12.5 && data.longitude == -34.5);
        data.fix_valid = true;
        assert(eos_gps_parse_gprmc(bad[i].rmc, &data) == 0);
        assert(!data.fix_valid);
        assert(data.latitude == 12.5 && data.longitude == -34.5);
    }

    assert(eos_gps_parse_gga(
        "$GPGGA,092750,0000.000,N,00000.000,W,1,08,0.9,10.0,M,0.0,M,,*59", &data) == 0);
    assert(data.fix_valid && data.latitude == 0.0 && data.longitude == 0.0);
    assert(eos_gps_parse_gprmc(
        "$GPRMC,092750,A,9000,N,18000,W,1.5,0.0,270526,,,A*6B", &data) == 0);
    assert(data.fix_valid && data.latitude == 90.0 && data.longitude == -180.0);
    /* 59.999... minutes is valid even if the result rounds to 13 degrees. */
    assert(eos_gps_parse_gga(
        "$GPGGA,092750,1259.9999999999999,N,12225.000,W,1,08,0.9,10.0,M,0.0,M,,*59", &data) == 0);
    assert(data.fix_valid && data.latitude > 12.999999 && data.latitude <= 13.0);
    assert(eos_gps_parse_gprmc(
        "$GPRMC,092750,A,3746.494,N,01259.9999999999999,W,1.5,0.0,270526,,,A*62", &data) == 0);
    assert(data.fix_valid && data.longitude < -12.999999 && data.longitude >= -13.0);
    assert(eos_gps_parse_gga(
        "$GPGGA,092750,4859.9999999999995,N,12225.000,W,1,08,0.9,10.0,M,0.0,M,,*5A", &data) == 0);
    assert(data.fix_valid && data.latitude > 48.999999 && data.latitude <= 49.0);
    printf("[PASS] gps requires complete numeric coordinate fields\n");
}

int main(void) {
    test_gga_valid_fix();
    test_gga_invalid_fix();
    test_gga_rejects_wrong_sentence();
    test_gga_rejects_null_args();
    test_gga_rejects_short_sentence();
    test_both_parsers_share_one_struct();
    test_coordinate_tokens();
    test_gga_rejects_out_of_range_coordinates();
    test_gprmc_rejects_out_of_range_coordinates();
    printf("All GPS NMEA unification tests passed.\n");
    return 0;
}
