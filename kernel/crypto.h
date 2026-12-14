#ifndef XV6_CRYPTO_H
#define XV6_CRYPTO_H

#include "types.h"

// Task 5 cryptography.  The primitives come from the ported TweetNaCl
// library (kernel/tweetnacl.c): SHA-512 for key derivation and
// XSalsa20-Poly1305 (crypto_secretbox) for authenticated file encryption.
// The legacy XTEA helpers are kept only for comparison in the report.

// On-disk format for encrypted files (all little-endian):
//   0  magic "ENC2"   4  flags   8  plaintext length
//   12 reserved
//   16 salt[16]  32 nonce[24]  56 ciphertext (16-byte MAC + sealed payload)
//
// The payload is XSalsa20-Poly1305 over a *sealed copy of this header* (56
// bytes) followed by the plaintext.  The outer header is only a hint used to
// find the salt/nonce; encread compares it against the authenticated inner
// copy, so every header field (magic, flags, length, salt, nonce) is covered
// by the MAC.
#define ENC2_MAGIC 0x32434E45UL
#define ENC_SALT   16
#define ENC_NONCE  24
#define ENC_TAG    16
#define ENC_HDR    56
#define ENC_INNER  56 // sealed copy of the header inside the payload
#define ENC_OVERHEAD (ENC_HDR + ENC_TAG + ENC_INNER)
#define ENC_MAX    1900 // largest plaintext; the file fits in one page

uint64 hash64(const void *buf, int n); // legacy FNV-1a (report comparison)
uint64 splitmix64(uint64 x);

// SHA-512 (TweetNaCl's block function plus a streaming wrapper) for the
// load-time and boot-time integrity checks.  Unlike FNV-1a this is
// collision-resistant, so an attacker cannot craft a modified image with the
// same digest.
typedef struct {
  uchar h[64];
  uchar buf[128];
  uint64 total;
  int fill;
} sha512_ctx;

void sha512_init(sha512_ctx *);
void sha512_update(sha512_ctx *, const void *, int);
void sha512_final(sha512_ctx *, uchar out[64]);
void sha512(const void *buf, int n, uchar out[64]);

// Legacy XTEA (64-bit block, 128-bit key), 32 cycles.
void xtea_encrypt(uint32 v[2], const uint32 k[4]);
void enc_stream(const uint32 key[4], uchar *buf, int n);

// Password + per-write salt -> 32-byte AEAD key (SHA-512 based KDF).
void kdf_key(const char *pass, const uchar *salt, uchar *key);

// Authenticated encryption using TweetNaCl crypto_secretbox.
//   aead_seal: out receives ENC_TAG + n bytes (MAC || ciphertext).
//   aead_open: in holds ENC_TAG + n bytes; out receives n plaintext bytes.
// Return 0 on success, -1 on authentication failure.
int aead_seal(const uchar *key, const uchar *nonce, uchar *out,
              const uchar *in, int n);
int aead_open(const uchar *key, const uchar *nonce, uchar *out,
              const uchar *in, int n);

#endif
