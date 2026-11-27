// Fingerprint of the Wii common key: the SHA-256 of its 16 bytes. NOT the key.
//
// A hash of a 128-bit secret does not contain the key and the key cannot be computed from it; it only answers
// "is this the key?" for a candidate somebody already has. Two users:
//   - swv-install checks the key the user supplies, so that a typing mistake is reported before any work starts;
//   - keyscan (installer/src/keyscan.c, run by installer/package.py and installer/keyscan.py) proves that no
//     shipped or tracked file contains the key, by hashing every 16-byte window and comparing with this value.
#ifndef SWV_INSTALL_KEY_FINGERPRINT_H
#define SWV_INSTALL_KEY_FINGERPRINT_H
#include <stdint.h>
static const uint8_t k_common_key_sha256[32] = {
  0xde, 0x38, 0xae, 0xab, 0x4f, 0xe0, 0xc3, 0x6d, 0x82, 0x8a, 0x47, 0xe6, 0xfd, 0x31, 0x51, 0x00,
  0xe7, 0xce, 0x23, 0x4d, 0x3b, 0x00, 0xaa, 0x25, 0xe6, 0xad, 0x6f, 0x5f, 0xf2, 0x82, 0x4a, 0xf8};
#endif
