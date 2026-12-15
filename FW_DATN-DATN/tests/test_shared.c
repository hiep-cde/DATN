#include "test_common.h"
#include "../Shared/ota_flash.h"
#include "../Shared/tb_json.h"
#include <string.h>

void run_shared_tests(void) {
    /* 1. IEEE 802.3 CRC32 standard test vector */
    static const uint8_t vec[] = "123456789";
    TEST_ASSERT(OtaFlashCrc(vec, 9U) == 0xCBF43926UL);

    uint32_t crc = UINT32_MAX;
    crc = OtaFlashCrcUpdate(crc, vec, 4U);
    crc = OtaFlashCrcUpdate(crc, vec + 4U, 5U);
    TEST_ASSERT((~crc) == 0xCBF43926UL);

    /* 2. OtaRecordValid boundary & integrity checks */
    OtaFlashRecord rec = {0};
    rec.magic = OTA_RECORD_MAGIC;
    rec.size  = 4096U;
    rec.crc   = 0x12345678UL;
    strcpy(rec.imei, "863110085265174");
    strcpy(rec.version, "1.1.3-release");
    rec.record_crc = OtaFlashCrc(&rec, offsetof(OtaFlashRecord, record_crc));
    TEST_ASSERT(OtaRecordValid(&rec));

    OtaFlashRecord bad = rec;
    bad.record_crc ^= 1U;
    TEST_ASSERT(!OtaRecordValid(&bad));

    bad = rec;
    bad.size = 15U;
    bad.record_crc = OtaFlashCrc(&bad, offsetof(OtaFlashRecord, record_crc));
    TEST_ASSERT(!OtaRecordValid(&bad));

    bad = rec;
    bad.size = OTA_SLOT_SIZE + 1U;
    bad.record_crc = OtaFlashCrc(&bad, offsetof(OtaFlashRecord, record_crc));
    TEST_ASSERT(!OtaRecordValid(&bad));

    bad = rec;
    bad.imei[15] = 'X';
    bad.record_crc = OtaFlashCrc(&bad, offsetof(OtaFlashRecord, record_crc));
    TEST_ASSERT(!OtaRecordValid(&bad));

    /* 3. OtaVectorValid Cortex-M3 Thumb reset & SRAM MSP validation */
    TEST_ASSERT(OtaVectorValid(0x2000C000UL, 0x08008101UL, 4096U));
    TEST_ASSERT(!OtaVectorValid(0x20000000UL, 0x08008101UL, 4096U)); /* zero stack */
    TEST_ASSERT(!OtaVectorValid(0x2000C004UL, 0x08008101UL, 4096U)); /* above 48KiB SRAM */
    TEST_ASSERT(!OtaVectorValid(0x2000BFFEUL, 0x08008101UL, 4096U)); /* unaligned MSP */
    TEST_ASSERT(!OtaVectorValid(0x2000C000UL, 0x08008100UL, 4096U)); /* missing Thumb bit */
    TEST_ASSERT(!OtaVectorValid(0x2000C000UL, 0x08009001UL, 4096U)); /* outside image */
    TEST_ASSERT(!OtaVectorValid(0x2000C000UL, 0x08008101UL, OTA_SLOT_SIZE + 1U));

    /* 3b. Shared BKP->DR4 handshake flag constants */
    TEST_ASSERT(OTA_BKP_FLAG_NONE == 0x0000U);
    TEST_ASSERT(OTA_BKP_FLAG_PENDING == 0xB007U);
    TEST_ASSERT(OTA_BKP_FLAG_UPDATED == 0xD04EU);
    TEST_ASSERT(OTA_BKP_FLAG_FAILED == 0xFA1LU);

    /* 4. TbJson helpers (string spoof isolation, bounds, escapes, floats) */
    const char *json =
        "{\"note\":\"fake \\\"fw_size\\\":100\",\"shared\":{\"fw_title\":\"863110085265174\","
        "\"fw_version\":\"v2.0\",\"fw_size\":65536,\"enabled\":true,\"moisture_min\":27.5,\"big\":\"4294967296\"}}";
    uint32_t uval = 0U;
    float fval = 0.0f;
    char sbuf[32];
    TEST_ASSERT(TbJsonGetUint32(json, "fw_size", &uval) && uval == 65536U);
    TEST_ASSERT(TbJsonGetUint32(json, "enabled", &uval) && uval == 1U);
    TEST_ASSERT(!TbJsonGetUint32(json, "big", &uval));
    TEST_ASSERT(TbJsonGetString(json, "fw_version", sbuf, sizeof(sbuf)) && strcmp(sbuf, "v2.0") == 0);
    TEST_ASSERT_NEAR(TbJsonGetFloat(json, "moisture_min", &fval) ? fval : -1.0f, 27.5f, 0.001f);

    TEST_ASSERT(!TbJsonGetString("{\"k\":\"ab\\\"c\"}", "k", sbuf, sizeof(sbuf)));
    TEST_ASSERT(!TbJsonGetUint32("{\"k\":123abc}", "k", &uval));
    TEST_ASSERT(!TbJsonGetUint32("{\"k\":true_flag}", "k", &uval));
    TEST_ASSERT(!TbJsonGetFloat("{\"k\":1e500}", "k", &fval));
    TEST_ASSERT(!TbJsonGetFloat("{\"k\":5.0bad}", "k", &fval));
    TEST_ASSERT(!TbJsonGetFloat("{\"k\":NaN}", "k", &fval));
}
