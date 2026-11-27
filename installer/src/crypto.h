// Small self-contained AES-128-CBC decryption, SHA-1 and SHA-256 for the installer (no dependencies).
#ifndef SWV_INSTALL_CRYPTO_H
#define SWV_INSTALL_CRYPTO_H
#include <stddef.h>
#include <stdint.h>

typedef struct { uint32_t rk[44]; uint8_t rk_bytes[176]; } aes128_dec_key; // decryption key schedule
void aes128_set_decrypt_key(aes128_dec_key* k, const uint8_t key[16]);
// in and out may be the same buffer; len is a multiple of 16
void aes128_cbc_decrypt(const aes128_dec_key* k, const uint8_t iv[16], const uint8_t* in, uint8_t* out, size_t len);

typedef struct { uint32_t h[5]; uint64_t len; uint8_t buf[64]; size_t n; } sha1_ctx;
void sha1_init(sha1_ctx* c);
void sha1_update(sha1_ctx* c, const void* data, size_t len);
void sha1_final(sha1_ctx* c, uint8_t out[20]);

typedef struct { uint32_t h[8]; uint64_t len; uint8_t buf[64]; size_t n; } sha256_ctx;
void sha256_init(sha256_ctx* c);
void sha256_update(sha256_ctx* c, const void* data, size_t len);
void sha256_final(sha256_ctx* c, uint8_t out[32]);

void hex_string(const uint8_t* in, size_t n, char* out); // out: 2n+1 bytes
#endif
