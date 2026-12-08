/**
 * @file    crypto_crc.c
 * @brief   Crypto and checksum utilities (CRC-16/MODBUS, MD5, CRC-32)
 */

#include "crypto_crc.h"
#include <string.h>

/* ========================================================================== */
/*  CRC-16/MODBUS                                                             */
/* ========================================================================== */
uint16_t crc16_modbus(const uint8_t *data, uint16_t len)
{
    uint16_t crc = 0xFFFFu;
    uint16_t i;
    uint8_t j;
    for (i = 0; i < len; i++)
    {
        crc ^= (uint16_t)data[i];
        for (j = 0; j < 8; j++)
        {
            if (crc & 0x0001u)
            {
                crc = (crc >> 1u) ^ 0xA001u;
            }
            else
            {
                crc >>= 1u;
            }
        }
    }
    return crc;
}

/* ========================================================================== */
/*  MD5 implementation (minimal, ~200B flash / ~100B RAM)                    */
/* ========================================================================== */

/* MD5 constants: T[i] = floor(2^32 * abs(sin(i+1))) */
static const uint32_t md5_T[64] = {
    0xd76aa478, 0xe8c7b756, 0x242070db, 0xc1bdceee, 0xf57c0faf, 0x4787c62a,
    0xa8304613, 0xfd469501, 0x698098d8, 0x8b44f7af, 0xffff5bb1, 0x895cd7be,
    0x6b901122, 0xfd987193, 0xa679438e, 0x49b40821, 0xf61e2562, 0xc040b340,
    0x265e5a51, 0xe9b6c7aa, 0xd62f105d, 0x02441453, 0xd8a1e681, 0xe7d3fbc8,
    0x21e1cde6, 0xc33707d6, 0xf4d50d87, 0x455a14ed, 0xa9e3e905, 0xfcefa3f8,
    0x676f02d9, 0x8d2a4c8a, 0xfffa3942, 0x8771f681, 0x6d9d6122, 0xfde5380c,
    0xa4beea44, 0x4bdecfa9, 0xf6bb4b60, 0xbebfbc70, 0x289b7ec6, 0xeaa127fa,
    0xd4ef3085, 0x04881d05, 0xd9d4d039, 0xe6db99e5, 0x1fa27cf8, 0xc4ac5665,
    0xf4292244, 0x432aff97, 0xab9423a7, 0xfc93a039, 0x655b59c3, 0x8f0ccc92,
    0xffeff47d, 0x85845dd1, 0x6fa87e4f, 0xfe2ce6e0, 0xa3014314, 0x4e0811a1,
    0xf7537e82, 0xbd3af235, 0x2ad7d2bb, 0xeb86d391};

/* Per-round shift amounts */
static const uint8_t md5_s[64] = {
    7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22,
    5, 9, 14, 20, 5, 9, 14, 20, 5, 9, 14, 20, 5, 9, 14, 20,
    4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23,
    6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21};

#define MD5_F(x, y, z) (((x) & (y)) | ((~(x)) & (z)))
#define MD5_G(x, y, z) (((x) & (z)) | ((y) & (~(z))))
#define MD5_H(x, y, z) ((x) ^ (y) ^ (z))
#define MD5_I(x, y, z) ((y) ^ ((x) | (~(z))))
#define MD5_ROTL(x, n) (((x) << (n)) | ((x) >> (32 - (n))))

static void md5_transform(uint32_t state[4], const uint8_t block[64])
{
    uint32_t a = state[0], b = state[1], c = state[2], d = state[3];
    uint32_t M[16];
    uint8_t i;
    uint32_t t;

    /* parse block into 16 little-endian 32-bit words */
    for (i = 0; i < 16; i++)
    {
        M[i] = (uint32_t)block[i * 4] | ((uint32_t)block[i * 4 + 1] << 8) | ((uint32_t)block[i * 4 + 2] << 16) | ((uint32_t)block[i * 4 + 3] << 24);
    }

    for (i = 0; i < 64; i++)
    {
        if (i < 16)
        {
            t = a + MD5_F(b, c, d) + M[i] + md5_T[i];
            a = d;
            d = c;
            c = b;
            b = b + MD5_ROTL(t, md5_s[i]);
        }
        else if (i < 32)
        {
            t = a + MD5_G(b, c, d) + M[(5 * i + 1) % 16] + md5_T[i];
            a = d;
            d = c;
            c = b;
            b = b + MD5_ROTL(t, md5_s[i]);
        }
        else if (i < 48)
        {
            t = a + MD5_H(b, c, d) + M[(3 * i + 5) % 16] + md5_T[i];
            a = d;
            d = c;
            c = b;
            b = b + MD5_ROTL(t, md5_s[i]);
        }
        else
        {
            t = a + MD5_I(b, c, d) + M[(7 * i) % 16] + md5_T[i];
            a = d;
            d = c;
            c = b;
            b = b + MD5_ROTL(t, md5_s[i]);
        }
    }

    state[0] += a;
    state[1] += b;
    state[2] += c;
    state[3] += d;
}

/**
 * @brief Compute MD5 of input data (up to 64 bytes, sufficient for 16-byte key)
 * @param input   Input data
 * @param len     Input length (must be <= 64)
 * @param output  16-byte MD5 digest
 */
void md5_compute(const uint8_t *input, uint32_t len, uint8_t output[16])
{
    uint32_t state[4] = {0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476};
    uint8_t block[64];
    uint8_t i;

    memset(block, 0, sizeof(block));
    memcpy(block, input, (len > 64) ? 64 : len);

    /* Append bit "1" after message */
    block[len] = 0x80;

    /* Append original length in bits (64-bit LE) at offset 56 */
    {
        uint64_t bits = (uint64_t)len * 8;
        block[56] = (uint8_t)(bits);
        block[57] = (uint8_t)(bits >> 8);
        block[58] = (uint8_t)(bits >> 16);
        block[59] = (uint8_t)(bits >> 24);
        block[60] = (uint8_t)(bits >> 32);
        block[61] = (uint8_t)(bits >> 40);
        block[62] = (uint8_t)(bits >> 48);
        block[63] = (uint8_t)(bits >> 56);
    }

    md5_transform(state, block);

    /* Write digest as little-endian bytes */
    for (i = 0; i < 4; i++)
    {
        output[i * 4 + 0] = (uint8_t)(state[i]);
        output[i * 4 + 1] = (uint8_t)(state[i] >> 8);
        output[i * 4 + 2] = (uint8_t)(state[i] >> 16);
        output[i * 4 + 3] = (uint8_t)(state[i] >> 24);
    }
}

/* ========================================================================== */
/*  MD5 streaming API (与 bootloader 侧 crypto_crc.c 同源移植)                */
/*  单块版 md5_compute 仅支持 len<=64; 大数据(固件自校验)必须用流式 API。      */
/* ========================================================================== */

void md5_init(md5_ctx *ctx)
{
    ctx->state[0] = 0x67452301u;
    ctx->state[1] = 0xefcdab89u;
    ctx->state[2] = 0x98badcfeu;
    ctx->state[3] = 0x10325476u;
    ctx->bitcount[0] = 0;
    ctx->bitcount[1] = 0;
    ctx->buflen = 0;
}

void md5_update(md5_ctx *ctx, const uint8_t *data, uint32_t len)
{
    uint32_t i = 0;

    /* Add incoming bytes to bit count */
    uint32_t t = ctx->bitcount[0];
    if ((ctx->bitcount[0] = t + (len << 3u)) < t)
    {
        ctx->bitcount[1]++; /* carry */
    }
    ctx->bitcount[1] += (len >> 29u);

    /* Process any pending data in buffer first */
    t = (t >> 3u) & 0x3Fu; /* bytes mod 64 */
    if (t > 0)
    {
        uint32_t n = (t + len < 64u) ? len : (64u - t);
        memcpy(&ctx->buffer[t], &data[0], n);
        if (t + n < 64u)
        {
            return;
        }
        md5_transform(ctx->state, ctx->buffer);
        i = n;
    }

    /* Process full 64-byte blocks */
    for (; i + 63u < len; i += 64u)
    {
        md5_transform(ctx->state, &data[i]);
    }

    /* Buffer remaining bytes */
    t = len - i;
    if (t > 0)
    {
        memcpy(ctx->buffer, &data[i], t);
    }
    ctx->buflen = t;
}

void md5_final(md5_ctx *ctx, uint8_t digest[16])
{
    uint8_t i;
    /* buflen∈[56,63] 时 padlen=120-buflen 最大 64, 再追加 8 字节长度字段
     * 共需 72 字节; 原 padding[64] 在 len%64>=56 时越界写 8 字节
     * (曾致固件自校验启动即崩, 尺寸依赖偶发; 该功能已移除, 修复保留) */
    uint8_t padding[72];
    uint32_t bits;
    uint32_t padlen;

    /* Save current length */
    bits = ctx->bitcount[0];
    {
        uint32_t bits_hi = ctx->bitcount[1];

        /* Padding: append 0x80, then zeros, then 64-bit LE length */
        memset(padding, 0, sizeof(padding));
        padding[0] = 0x80u;

        /* Compute how many padding bytes we need */
        padlen = (ctx->buflen < 56u) ? (56u - ctx->buflen) : (120u - ctx->buflen);

        /* Pad with the length appended at the end */
        padding[padlen + 0] = (uint8_t)(bits);
        padding[padlen + 1] = (uint8_t)(bits >> 8u);
        padding[padlen + 2] = (uint8_t)(bits >> 16u);
        padding[padlen + 3] = (uint8_t)(bits >> 24u);
        padding[padlen + 4] = (uint8_t)(bits_hi);
        padding[padlen + 5] = (uint8_t)(bits_hi >> 8u);
        padding[padlen + 6] = (uint8_t)(bits_hi >> 16u);
        padding[padlen + 7] = (uint8_t)(bits_hi >> 24u);

        md5_update(ctx, padding, padlen + 8u);
    }

    /* Write digest as little-endian bytes */
    for (i = 0; i < 4; i++)
    {
        digest[i * 4 + 0] = (uint8_t)(ctx->state[i]);
        digest[i * 4 + 1] = (uint8_t)(ctx->state[i] >> 8u);
        digest[i * 4 + 2] = (uint8_t)(ctx->state[i] >> 16u);
        digest[i * 4 + 3] = (uint8_t)(ctx->state[i] >> 24u);
    }
}

#define MD5_FLASH_CHUNK  64U

void md5_from_flash(uint32_t addr, uint32_t len, uint8_t digest[16])
{
    md5_ctx ctx;
    uint32_t remaining = len;
    uint32_t offset = 0;

    md5_init(&ctx);

    while (remaining >= MD5_FLASH_CHUNK)
    {
        const uint8_t *ptr = (const uint8_t *)(addr + offset);
        md5_update(&ctx, ptr, MD5_FLASH_CHUNK);
        offset += MD5_FLASH_CHUNK;
        remaining -= MD5_FLASH_CHUNK;
    }

    if (remaining > 0)
    {
        const uint8_t *ptr = (const uint8_t *)(addr + offset);
        md5_update(&ctx, ptr, remaining);
    }

    md5_final(&ctx, digest);
}

/* ========================================================================== */
/*  CRC-32 (for Flash parameter block integrity)                              */
/* ========================================================================== */
uint32_t crc32_compute(const uint8_t *data, uint32_t len)
{
    uint32_t crc = 0xFFFFFFFFu;
    uint32_t i;
    uint8_t j;
    for (i = 0; i < len; i++)
    {
        crc ^= (uint32_t)data[i];
        for (j = 0; j < 8; j++)
        {
            if (crc & 1u)
            {
                crc = (crc >> 1u) ^ 0xEDB88320u;
            }
            else
            {
                crc >>= 1u;
            }
        }
    }
    return ~crc;
}
