/* Noise_NNpsk0_25519_ChaChaPoly_SHA256, responder side (see esphome_noise.h).
 *
 *   -> psk, e        initiator's ephemeral key, tag of an empty payload
 *   <- e, ee         our ephemeral key, tag of an empty payload
 *
 * Follows the Noise spec (revision 34): SymmetricState with HASHLEN 32, HKDF over HMAC-SHA256,
 * and, as in every PSK handshake, MixKey(e.public_key) after each e token. */
#include <string.h>
#include "esp_random.h"
#include "mbedtls/sha256.h"
#include "mbedtls/md.h"
#include "mbedtls/chachapoly.h"
#include "mbedtls/ecdh.h"
#include "mbedtls/platform_util.h"
#include "esphome_noise.h"

static const char PROTOCOL[] = "Noise_NNpsk0_25519_ChaChaPoly_SHA256";

typedef struct {
    uint8_t ck[32], h[32];
    noise_cipher_t c;
    bool has_k;
} sym_t;

static void hmac(const uint8_t key[32], const uint8_t *a, size_t al, const uint8_t *b, size_t bl, uint8_t out[32])
{
    mbedtls_md_context_t ctx;
    mbedtls_md_init(&ctx);
    mbedtls_md_setup(&ctx, mbedtls_md_info_from_type(MBEDTLS_MD_SHA256), 1);
    mbedtls_md_hmac_starts(&ctx, key, 32);
    if (al) mbedtls_md_hmac_update(&ctx, a, al);
    if (bl) mbedtls_md_hmac_update(&ctx, b, bl);
    mbedtls_md_hmac_finish(&ctx, out);
    mbedtls_md_free(&ctx);
}

/* HKDF(ck, ikm) -> o1, o2 and (if o3) o3 */
static void hkdf(const uint8_t ck[32], const uint8_t *ikm, size_t len, uint8_t o1[32], uint8_t o2[32], uint8_t *o3)
{
    uint8_t tk[32], one = 1, two = 2, three = 3;
    hmac(ck, ikm, len, NULL, 0, tk);
    hmac(tk, &one, 1, NULL, 0, o1);
    hmac(tk, o1, 32, &two, 1, o2);
    if (o3) hmac(tk, o2, 32, &three, 1, o3);
    mbedtls_platform_zeroize(tk, sizeof(tk));
}

static void mix_hash(sym_t *s, const uint8_t *d, size_t n)
{
    mbedtls_sha256_context c;
    mbedtls_sha256_init(&c);
    mbedtls_sha256_starts(&c, 0);
    mbedtls_sha256_update(&c, s->h, 32);
    if (n) mbedtls_sha256_update(&c, d, n);
    mbedtls_sha256_finish(&c, s->h);
    mbedtls_sha256_free(&c);
}

static void mix_key(sym_t *s, const uint8_t *ikm, size_t n)
{
    uint8_t ck[32];
    hkdf(s->ck, ikm, n, ck, s->c.k, NULL);
    memcpy(s->ck, ck, 32);
    s->c.n = 0;
    s->has_k = true;
}

static void mix_key_and_hash(sym_t *s, const uint8_t *ikm, size_t n)
{
    uint8_t ck[32], th[32];
    hkdf(s->ck, ikm, n, ck, th, s->c.k);
    memcpy(s->ck, ck, 32);
    mix_hash(s, th, 32);
    s->c.n = 0;
    s->has_k = true;
}

/* ChaChaPoly nonce: 32 zero bits, then the counter little-endian */
static void nonce(uint64_t n, uint8_t out[12])
{
    memset(out, 0, 4);
    for (int i = 0; i < 8; i++) out[4 + i] = (uint8_t)(n >> (8 * i));
}

static bool aead(noise_cipher_t *c, bool enc, const uint8_t *ad, size_t adl, const uint8_t *in, size_t len, uint8_t *out)
{
    if (c->n == UINT64_MAX) return false;   /* nonce exhausted (never in practice) */
    uint8_t iv[12];
    nonce(c->n, iv);
    mbedtls_chachapoly_context ctx;
    mbedtls_chachapoly_init(&ctx);
    int r = mbedtls_chachapoly_setkey(&ctx, c->k);
    if (!r) {
        if (enc) r = mbedtls_chachapoly_encrypt_and_tag(&ctx, len, iv, ad, adl, in, out, out + len);
        else r = len < NOISE_TAG_LEN ? -1 :
                 mbedtls_chachapoly_auth_decrypt(&ctx, len - NOISE_TAG_LEN, iv, ad, adl, in + len - NOISE_TAG_LEN, in, out);
    }
    mbedtls_chachapoly_free(&ctx);
    if (r) return false;
    c->n++;
    return true;
}

bool noise_encrypt(noise_cipher_t *c, const uint8_t *in, size_t len, uint8_t *out) { return aead(c, true, NULL, 0, in, len, out); }
bool noise_decrypt(noise_cipher_t *c, const uint8_t *in, size_t len, uint8_t *out) { return aead(c, false, NULL, 0, in, len, out); }

static int rng(void *arg, unsigned char *buf, size_t len) { (void)arg; esp_fill_random(buf, len); return 0; }

/* X25519: a fresh key pair (pub little-endian) and the shared secret with peer */
static bool x25519(const uint8_t peer[32], uint8_t pub[32], uint8_t shared[32])
{
    mbedtls_ecp_group g;
    mbedtls_mpi d, z;
    mbedtls_ecp_point q, p;
    mbedtls_ecp_group_init(&g);
    mbedtls_mpi_init(&d); mbedtls_mpi_init(&z);
    mbedtls_ecp_point_init(&q); mbedtls_ecp_point_init(&p);
    uint8_t u[32];
    memcpy(u, peer, 32);
    u[31] &= 0x7f;                                     /* RFC 7748: ignore the top bit */
    bool ok = !mbedtls_ecp_group_load(&g, MBEDTLS_ECP_DP_CURVE25519)
           && !mbedtls_ecdh_gen_public(&g, &d, &q, rng, NULL)
           && !mbedtls_mpi_write_binary_le(&q.MBEDTLS_PRIVATE(X), pub, 32)
           && !mbedtls_mpi_read_binary_le(&p.MBEDTLS_PRIVATE(X), u, 32)
           && !mbedtls_mpi_lset(&p.MBEDTLS_PRIVATE(Z), 1)
           && !mbedtls_ecdh_compute_shared(&g, &z, &p, &d, rng, NULL)
           && !mbedtls_mpi_write_binary_le(&z, shared, 32);
    mbedtls_ecp_group_free(&g);
    mbedtls_mpi_free(&d); mbedtls_mpi_free(&z);
    mbedtls_ecp_point_free(&q); mbedtls_ecp_point_free(&p);
    mbedtls_platform_zeroize(u, sizeof(u));
    return ok;
}

noise_result_t noise_responder_handshake(const uint8_t psk[NOISE_KEY_LEN], const uint8_t *prologue, size_t prologue_len,
                                         const uint8_t *msg1, uint8_t *reply, noise_cipher_t *send, noise_cipher_t *recv)
{
    sym_t s = {0};
    noise_result_t res = NOISE_ERROR;
    uint8_t shared[32], empty[1];
    /* the name is longer than HASHLEN: h = HASH(name) */
    mbedtls_sha256((const uint8_t *)PROTOCOL, sizeof(PROTOCOL) - 1, s.h, 0);
    memcpy(s.ck, s.h, 32);
    mix_hash(&s, prologue, prologue_len);

    /* <- psk, e, payload */
    mix_key_and_hash(&s, psk, NOISE_KEY_LEN);
    const uint8_t *re = msg1;
    mix_hash(&s, re, 32);
    mix_key(&s, re, 32);
    if (!aead(&s.c, false, s.h, 32, msg1 + 32, NOISE_TAG_LEN, empty)) { res = NOISE_MAC_FAILURE; goto out; }
    mix_hash(&s, msg1 + 32, NOISE_TAG_LEN);

    /* -> e, ee, payload */
    if (!x25519(re, reply, shared)) goto out;
    mix_hash(&s, reply, 32);
    mix_key(&s, reply, 32);
    mix_key(&s, shared, 32);
    if (!aead(&s.c, true, s.h, 32, empty, 0, reply + 32)) goto out;
    mix_hash(&s, reply + 32, NOISE_TAG_LEN);

    /* Split: the initiator sends with the first key, so we receive with it */
    hkdf(s.ck, NULL, 0, recv->k, send->k, NULL);
    recv->n = send->n = 0;
    res = NOISE_OK;
out:
    mbedtls_platform_zeroize(&s, sizeof(s));
    mbedtls_platform_zeroize(shared, sizeof(shared));
    return res;
}
