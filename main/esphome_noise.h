#pragma once
/* Noise_NNpsk0_25519_ChaChaPoly_SHA256, responder side, as the ESPHome native API uses it
 * (issue #77 step 3). Built on mbedTLS: X25519, ChaCha20-Poly1305, SHA-256 / HMAC. */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define NOISE_KEY_LEN 32
#define NOISE_TAG_LEN 16
#define NOISE_HS_LEN  48          /* each handshake message: ephemeral key + tag of an empty payload */

typedef struct { uint8_t k[NOISE_KEY_LEN]; uint64_t n; } noise_cipher_t;

typedef enum { NOISE_OK = 0, NOISE_MAC_FAILURE, NOISE_ERROR } noise_result_t;

/* Read the initiator's first message (msg1, NOISE_HS_LEN bytes) and write the reply (reply,
 * NOISE_HS_LEN bytes). On NOISE_OK, send / recv hold the transport keys. */
noise_result_t noise_responder_handshake(const uint8_t psk[NOISE_KEY_LEN], const uint8_t *prologue, size_t prologue_len,
                                         const uint8_t *msg1, uint8_t *reply, noise_cipher_t *send, noise_cipher_t *recv);

/* Transport messages: out gets len + NOISE_TAG_LEN bytes (encrypt) or len - NOISE_TAG_LEN
 * bytes (decrypt). in and out may be the same buffer. */
bool noise_encrypt(noise_cipher_t *c, const uint8_t *in, size_t len, uint8_t *out);
bool noise_decrypt(noise_cipher_t *c, const uint8_t *in, size_t len, uint8_t *out);
