#include "env_dht11.h"

dht11_status_t env_dht11_decode(const uint8_t frame[5],
                                int32_t *temp_centi, uint16_t *rh_centi) {
    if (!frame || !temp_centi || !rh_centi) return DHT11_INVALID_VALUE;
    if ((uint8_t)((unsigned)frame[0] + frame[1] + frame[2] + frame[3]) != frame[4])
        return DHT11_BAD_CHECKSUM;

    const unsigned tenth = frame[3] & 0x7Fu;

    /* The December 2022 ASAIR DHT11 manual documents fractional RH.
     * A zero fraction also covers the integer-only format. */
    if (frame[1] > 9u || tenth > 9u) return DHT11_INVALID_VALUE;

    int32_t temp = (int32_t)frame[2] * 100 + (int32_t)tenth * 10;
    if (frame[3] & 0x80u) temp = -temp;
    const unsigned rh = (unsigned)frame[0] * 100u + (unsigned)frame[1] * 10u;
    if (temp < -2000 || temp > 6000 || rh < 500u || rh > 9500u)
        return DHT11_INVALID_VALUE;

    *temp_centi = temp;
    *rh_centi = (uint16_t)rh;
    return DHT11_OK;
}

int env_dht11_bit(uint32_t high_us) {
    if (high_us >= 10u && high_us <= 43u) return 0;
    if (high_us >= 52u && high_us <= 100u) return 1;
    return -1;
}
