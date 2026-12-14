#include "types.h"
#include "param.h"
#include "riscv.h"
#include "defs.h"
#include "crypto.h"
#include "tweetnacl.h"

// ---------------------------------------------------------------------------
// SHA-512 (Task 5): streaming wrapper around TweetNaCl's crypto_hashblocks.
// Used by exec (whole file) and bootcheck (kernel .text + .rodata).
// ---------------------------------------------------------------------------
static const uchar sha512_iv[64] = {
  0x6a, 0x09, 0xe6, 0x67, 0xf3, 0xbc, 0xc9, 0x08, 0xbb, 0x67, 0xae, 0x85,
  0x84, 0xca, 0xa7, 0x3b, 0x3c, 0x6e, 0xf3, 0x72, 0xfe, 0x94, 0xf8, 0x2b,
  0xa5, 0x4f, 0xf5, 0x3a, 0x5f, 0x1d, 0x36, 0xf1, 0x51, 0x0e, 0x52, 0x7f,
  0xad, 0xe6, 0x82, 0xd1, 0x9b, 0x05, 0x68, 0x8c, 0x2b, 0x3e, 0x6c, 0x1f,
  0x1f, 0x83, 0xd9, 0xab, 0xfb, 0x41, 0xbd, 0x6b, 0x5b, 0xe0, 0xcd, 0x19,
  0x13, 0x7e, 0x21, 0x79,
};

void
sha512_init(sha512_ctx *c)
{
  memmove(c->h, sha512_iv, 64);
  c->total = 0;
  c->fill = 0;
}

void
sha512_update(sha512_ctx *c, const void *data, int n)
{
  const uchar *p = data;

  if (n <= 0)
    return;
  c->total += n;
  if (c->fill) {
    int need = 128 - c->fill;
    int take = n < need ? n : need;
    memmove(c->buf + c->fill, p, take);
    c->fill += take;
    p += take;
    n -= take;
    if (c->fill == 128) {
      crypto_hashblocks(c->h, c->buf, 128);
      c->fill = 0;
    }
  }
  while (n >= 128) {
    crypto_hashblocks(c->h, p, 128);
    p += 128;
    n -= 128;
  }
  if (n > 0) {
    memmove(c->buf, p, n);
    c->fill = n;
  }
}

void
sha512_final(sha512_ctx *c, uchar out[64])
{
  uint64 bits = c->total << 3;

  c->buf[c->fill++] = 0x80;
  if (c->fill > 112) {
    memset(c->buf + c->fill, 0, 128 - c->fill);
    crypto_hashblocks(c->h, c->buf, 128);
    c->fill = 0;
  }
  memset(c->buf + c->fill, 0, 112 - c->fill);
  // SHA-512 uses a 128-bit length; inputs here are far below 2^61 bytes.
  memset(c->buf + 112, 0, 8);
  for (int i = 0; i < 8; i++)
    c->buf[120 + i] = (bits >> (56 - 8 * i)) & 0xff;
  crypto_hashblocks(c->h, c->buf, 128);
  memmove(out, c->h, 64);
  memset(c, 0, sizeof(*c)); // hash state is public, but do not leave stale data
}

void
sha512(const void *buf, int n, uchar out[64])
{
  sha512_ctx c;

  sha512_init(&c);
  sha512_update(&c, buf, n);
  sha512_final(&c, out);
}

// FNV-1a 64-bit; kept only to compare the old design in the report.
uint64
hash64(const void *buf, int n)
{
  const uchar *p = buf;
  uint64 h = 0xcbf29ce484222325UL;

  for (int i = 0; i < n; i++) {
    h ^= p[i];
    h *= 0x100000001b3UL;
  }
  return h;
}

// splitmix64: cheap key-derivation mixing function (legacy XTEA demo).
uint64
splitmix64(uint64 x)
{
  x += 0x9e3779b97f4a7c15UL;
  x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9UL;
  x = (x ^ (x >> 27)) * 0x94d049bb133111ebUL;
  return x ^ (x >> 31);
}

static void
xtea_encrypt_one(uint32 v[2], const uint32 k[4])
{
  uint32 v0 = v[0], v1 = v[1];
  uint32 sum = 0;
  const uint32 delta = 0x9e3779b9UL;

  for (int i = 0; i < 32; i++) {
    v0 += (((v1 << 4) ^ (v1 >> 5)) + v1) ^ (sum + k[sum & 3]);
    sum += delta;
    v1 += (((v0 << 4) ^ (v0 >> 5)) + v0) ^ (sum + k[(sum >> 11) & 3]);
  }
  v[0] = v0;
  v[1] = v1;
}

void
xtea_encrypt(uint32 v[2], const uint32 k[4])
{
  xtea_encrypt_one(v, k);
}

// Counter mode: keystream block j = XTEA(key, j), XORed into the buffer.
// The same call decrypts, so readers just run it again.
void
enc_stream(const uint32 key[4], uchar *buf, int n)
{
  int off = 0;
  uint64 ctr = 0;

  while (off < n) {
    uint32 v[2];
    v[0] = (uint32)ctr;
    v[1] = (uint32)(ctr >> 32);
    xtea_encrypt_one(v, key);
    uchar *ks = (uchar *)v;

    for (int i = 0; i < 8 && off < n; i++, off++)
      buf[off] ^= ks[i];
    ctr++;
  }
}

// ---------------------------------------------------------------------------
// Task 5 v2: SHA-512 KDF + XSalsa20-Poly1305 AEAD from TweetNaCl.
// ---------------------------------------------------------------------------

// key = iterated SHA-512("xv6-enc-v3" || password || salt)[0..31].
// A fresh 16-byte salt is stored in every encrypted file, so the same
// password yields a different key (and different ciphertext) per write.  The
// iteration count is not a substitute for a memory-hard KDF, but it makes
// offline guessing several thousand times more expensive.
#define KDF_ROUNDS 2048

void
kdf_key(const char *pass, const uchar *salt, uchar *key)
{
  static const char domain[] = "xv6-enc-v3";
  uchar buf[128];
  uchar cur[64], next[64];
  int n = 0;

  for (int i = 0; i < (int)sizeof(domain) - 1; i++)
    buf[n++] = domain[i];
  for (int i = 0; pass[i] && i < 63; i++)
    buf[n++] = pass[i];
  for (int i = 0; i < ENC_SALT; i++)
    buf[n++] = salt[i];

  crypto_hash_sha512(cur, buf, n);
  for (int r = 1; r < KDF_ROUNDS; r++) {
    crypto_hash_sha512(next, cur, 64);
    memmove(cur, next, 64);
  }
  for (int i = 0; i < 32; i++)
    key[i] = cur[i];

  rust_zeroize(buf, sizeof(buf));
  rust_zeroize(cur, sizeof(cur));
  rust_zeroize(next, sizeof(next));
}

// crypto_secretbox wants a plaintext buffer whose first 32 bytes are zero and
// produces a ciphertext buffer whose first 16 bytes are zero.  A temporary
// page arranges both, keeping large buffers off the 4 KB kernel stack.
int
aead_seal(const uchar *key, const uchar *nonce, uchar *out, const uchar *in,
          int n)
{
  char *page;
  uchar *m;
  uchar *c;

  if (n < 0 || n > ENC_INNER + ENC_MAX || (page = kalloc()) == 0)
    return -1;
  m = (uchar *)page;
  c = (uchar *)page + 2048;
  memset(m, 0, 32);
  memmove(m + 32, in, n);
  crypto_secretbox(c, m, 32 + n, nonce, key);
  memmove(out, c + 16, n + ENC_TAG);
  rust_zeroize(m, 32 + n);
  kfree(page);
  return 0;
}

int
aead_open(const uchar *key, const uchar *nonce, uchar *out, const uchar *in,
          int n)
{
  char *page;
  uchar *m;
  uchar *c;
  int ret = -1;

  if (n < 0 || n > ENC_INNER + ENC_MAX || (page = kalloc()) == 0)
    return -1;
  m = (uchar *)page;
  c = (uchar *)page + 2048;
  memset(c, 0, 16);
  memmove(c + 16, in, n + ENC_TAG);
  if (crypto_secretbox_open(m, c, 32 + n, nonce, key) == 0) {
    memmove(out, m + 32, n);
    ret = 0;
  }
  rust_zeroize(m, 32 + n);
  kfree(page);
  return ret;
}
