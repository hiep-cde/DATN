#include "test_common.h"
#include "../DoAn/Core/Libraries/GPS/GPS.c"
#include <stdio.h>
#include <string.h>

static void build_nmea(char *dst, size_t cap, const char *body) {
    uint8_t csum = 0U;
    for (const char *p = body + 1; *p != '\0'; p++) {
        csum ^= (uint8_t)(*p);
    }
    snprintf(dst, cap, "%s*%02X", body, (unsigned)csum);
}

void run_gps_tests(void) {
    char line[GPS_LINE_MAX_LEN];

    /* 1. Strict *XX checksum verification */
    build_nmea(line, sizeof(line), "$GPRMC,123519,A,1045.7573,N,10639.6103,E,0.50,0.0,101226,,,A");
    TEST_ASSERT(GPS_VerifyChecksum(line) == 1U);

    TEST_ASSERT(GPS_VerifyChecksum("$GPRMC,123519,A,1045.7573,N") == 0U); /* missing *XX rejected */
    size_t len = strlen(line);
    line[len - 1U] ^= 0x01U; /* corrupt checksum char */
    TEST_ASSERT(GPS_VerifyChecksum(line) == 0U);

    build_nmea(line, sizeof(line), "$GPRMC,123519,A,1045.7573,N,10639.6103,E,0.50,0.0,101226,,,A");
    strcat(line, "X"); /* trailing byte after *HH */
    TEST_ASSERT(GPS_VerifyChecksum(line) == 0U);

    /* 2. Leap day UTC+7 midnight rollover: 2024-02-28 18:30:00 UTC -> 2024-02-29 01:30:00 */
    GPS_Handle_t gps = {0};
    build_nmea(line, sizeof(line), "$GPRMC,183000,A,1045.7573,N,10639.6103,E,2.00,0.0,280224,,,A");
    GPS_ParseLine(&gps, line, 1000U);
    TEST_ASSERT(gps.data.fix == 1U);
    TEST_ASSERT(gps.data.year == 2024U && gps.data.month == 2U && gps.data.day == 29U);
    TEST_ASSERT(gps.data.hour == 1U && gps.data.minute == 30U && gps.data.second == 0U);
    TEST_ASSERT_NEAR(gps.data.lat, 10.76262f, 0.0001f);
    TEST_ASSERT_NEAR(gps.data.lon, 106.66017f, 0.0001f);
    TEST_ASSERT_NEAR(gps.data.speed_kmh, 3.704f, 0.01f);

    /* 3. Year rollover UTC+7: 2025-12-31 20:05:10 UTC -> 2026-01-01 03:05:10 */
    build_nmea(line, sizeof(line), "$GPRMC,200510,A,1045.7573,N,10639.6103,E,0.0,0.0,311225,,,A");
    GPS_ParseLine(&gps, line, 2000U);
    TEST_ASSERT(gps.data.year == 2026U && gps.data.month == 1U && gps.data.day == 1U);
    TEST_ASSERT(gps.data.hour == 3U && gps.data.minute == 5U && gps.data.second == 10U);

    /* 4. GGA sets gga_valid, satellites, altitude */
    build_nmea(line, sizeof(line), "$GPGGA,200510,1045.7573,N,10639.6103,E,1,09,0.9,14.2,M,-2.4,M,,");
    GPS_ParseLine(&gps, line, 2050U);
    TEST_ASSERT(gps.data.gga_valid == 1U);
    TEST_ASSERT(gps.data.fix_quality == 1U);
    TEST_ASSERT(gps.data.sats == 9U);
    TEST_ASSERT_NEAR(gps.data.altitude, 14.2f, 0.01f);

    /* 5. Non-finite strtof values in GGA/RMC are ignored safely */
    build_nmea(line, sizeof(line), "$GPGGA,200511,1045.7573,N,10639.6103,E,1,09,0.9,nan,M,-2.4,M,,");
    GPS_ParseLine(&gps, line, 2060U);
    TEST_ASSERT_NEAR(gps.data.altitude, 14.2f, 0.01f);
}
