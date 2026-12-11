/**
 * @file model-mmo.c
 * 用 OpenSSL 提供主机模型的 Zigbee AES-MMO 原语.
 * @author B91 EZSP Dongle contributors
 * @date 2026-12-11
 * @copyright Copyright 2026 B91 EZSP Dongle contributors. SPDX-License-Identifier: Apache-2.0
 */
#include <stdint.h>
#include <string.h>
#include <openssl/aes.h>

void ss_mmoHash(uint8_t *message, uint8_t length, uint8_t *out)
{
    uint8_t padded[288] = {0};
    unsigned size = (length + 3 + 15) & ~15u;
    memcpy(padded, message, length);
    padded[length] = 0x80;
    padded[size - 2] = length >> 5;
    padded[size - 1] = length << 3;
    memset(out, 0, 16);
    for (unsigned i = 0; i < size; i += 16)
    {
        AES_KEY aes;
        AES_set_encrypt_key(out, 128, &aes);
        AES_encrypt(padded + i, out, &aes);
        for (unsigned j = 0; j < 16; j++)
        {
            out[j] ^= padded[i + j];
        }
    }
}
