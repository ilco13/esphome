#pragma once
/* Small self-contained SHA-256 / HMAC-SHA256 / PBKDF2-HMAC-SHA256 (FIPS 180-4, RFC 2104, RFC 8018).
 * No dependency: unit-tested on the host. */
#include <stdint.h>
#include <stddef.h>

typedef struct {
    uint32_t h[8];
    uint64_t len;
    uint8_t buf[64];
    size_t blen;
} sha256_ctx_t;

void sha256_init(sha256_ctx_t *c);
void sha256_update(sha256_ctx_t *c, const void *data, size_t len);
void sha256_final(sha256_ctx_t *c, uint8_t out[32]);
void sha256(const void *data, size_t len, uint8_t out[32]);
void app_hmac_sha256(const uint8_t *key, size_t klen, const uint8_t *msg, size_t mlen, uint8_t out[32]);
void app_pbkdf2_sha256(const uint8_t *pw, size_t pwlen, const uint8_t *salt, size_t slen,
                   uint32_t iterations, uint8_t *out, size_t outlen);
