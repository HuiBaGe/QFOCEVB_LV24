#ifndef CRYPTO_CRC_H
#define CRYPTO_CRC_H

#include <stdint.h>

/* CRC-16/MODBUS */
uint16_t crc16_modbus(const uint8_t *data, uint16_t len);

/* CRC-32 */
uint32_t crc32_compute(const uint8_t *data, uint32_t len);

/* MD5 (supports up to 64 bytes input ONLY - single block, legacy auth use) */
void md5_compute(const uint8_t *input, uint32_t len, uint8_t output[16]);

/* MD5 streaming API (与 bootloader 同源; 大数据如固件自校验必须用这套) */
typedef struct
{
    uint32_t state[4];
    uint32_t bitcount[2];
    uint8_t  buffer[64];
    uint32_t buflen;
} md5_ctx;

void md5_init(md5_ctx *ctx);
void md5_update(md5_ctx *ctx, const uint8_t *data, uint32_t len);
void md5_final(md5_ctx *ctx, uint8_t digest[16]);
void md5_from_flash(uint32_t addr, uint32_t len, uint8_t digest[16]);

#endif
