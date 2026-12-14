// Task 5: secure channel protocol (SCP/1) demo.
//
// xv6 has no NIC driver in this tree, so the "network" here is a loopback
// transport made of pipes with an active middle process.  The protocol itself
// is what matters:
//
//   1. Client and server create ephemeral X25519 keypairs and exchange public
//      keys plus 192-bit random nonces (client hello / server hello).
//   2. Both compute shared = X25519(sk, peer_pk) and derive
//        base = SHA-512("SCP1-sess" || shared || transcript)
//        k_c2s = SHA-512("SCP1-c2s" || base),  k_s2c = SHA-512("SCP1-s2c" || base)
//      giving forward secrecy: the session keys die with the ephemeral keys.
//   3. A pre-shared key authenticates the handshake:
//        ka = SHA-512("SCP1-auth" || psk || transcript)
//      Client and server exchange AEAD tags over the transcript; a MITM
//      without the PSK cannot produce them.
//   4. Data frames are [u64 seq in clear || XSalsa20-Poly1305(k_dir, nonce=seq,
//      text)].  The receiver only accepts seq == expected, so replays and
//      reordering are rejected before decryption.
//
// Modes (run the demo with one of them):
//   secchan ok          normal authenticated exchange
//   secchan eavesdrop   middle hex-dumps every frame (only ciphertext visible)
//   secchan tamper      middle flips one bit of the client confirmation tag
//   secchan replay      middle replays the first data frame instead of the second
//
// The middle process plays the network.  It never learns the PSK, so it can
// observe, delay, modify or replay frames, but it cannot forge a session.

#include "kernel/types.h"
#include "kernel/stat.h"
#include "user/user.h"
#include "kernel/tweetnacl.h"

#define MAXMSG   128
#define MAXFRAME 256
#define HS_LEN   (4 + 32 + 24) // magic || ephemeral pk || nonce
#define TR_LEN   (32 + 24 + 32 + 24)

enum { M_OK, M_EAVESDROP, M_TAMPER, M_REPLAY };

static void
secure_zero(void *p, int n)
{
  volatile uchar *q = p;
  for (int i = 0; i < n; i++)
    q[i] = 0;
}

static void
put32(uchar *p, uint32 v)
{
  p[0] = v >> 24;
  p[1] = v >> 16;
  p[2] = v >> 8;
  p[3] = v;
}

static uint32
get32(const uchar *p)
{
  return ((uint32)p[0] << 24) | ((uint32)p[1] << 16) | ((uint32)p[2] << 8) |
         (uint32)p[3];
}

static void
put64(uchar *p, uint64 v)
{
  for (int i = 0; i < 8; i++)
    p[7 - i] = v >> (8 * i);
}

static uint64
get64(const uchar *p)
{
  uint64 v = 0;
  for (int i = 0; i < 8; i++)
    v = (v << 8) | p[i];
  return v;
}

static int
xread(int fd, void *buf, int n)
{
  char *p = buf;
  int got = 0;

  while (got < n) {
    int r = read(fd, p + got, n - got);
    if (r <= 0)
      return -1;
    got += r;
  }
  return 0;
}

static int
xwrite(int fd, const void *buf, int n)
{
  const char *p = buf;
  int put = 0;

  while (put < n) {
    int r = write(fd, p + put, n - put);
    if (r <= 0)
      return -1;
    put += r;
  }
  return 0;
}

static int
send_frame(int fd, const uchar *buf, int len)
{
  uchar hdr[4];

  if (len < 0 || len > MAXFRAME)
    return -1;
  put32(hdr, len);
  if (xwrite(fd, hdr, 4) < 0)
    return -1;
  return xwrite(fd, buf, len);
}

// Returns the payload length, or -1 on a closed/invalid channel.
static int
recv_frame(int fd, uchar *buf, int max)
{
  uchar hdr[4];
  int len;

  if (xread(fd, hdr, 4) < 0)
    return -1;
  len = get32(hdr);
  if (len < 0 || len > max)
    return -1;
  if (xread(fd, buf, len) < 0)
    return -1;
  return len;
}

// Client and server run concurrently; the console driver serializes only one
// UART character at a time, so directly printf()ing would interleave lines.
// All three processes share a pipe that holds a one-byte "print token": a
// process takes the token, emits its whole line, and gives the token back.
static int print_token[2] = {-1, -1};

static void
say(const char *a, const char *b, const char *c, const char *d, const char *e,
    const char *f)
{
  const char *parts[6] = {a, b, c, d, e, f};
  char buf[320];
  char tok = 0;
  int n = 0;

  for (int i = 0; i < 6; i++)
    for (const char *p = parts[i]; p && *p && n < (int)sizeof(buf); p++)
      buf[n++] = *p;
  if (n == 0)
    return;
  if (print_token[0] >= 0)
    read(print_token[0], &tok, 1);
  write(1, buf, n);
  if (print_token[1] >= 0)
    write(print_token[1], &tok, 1);
}

static void
numstr(int v, char *out)
{
  char tmp[12];
  int n = 0, m = 0;

  if (v == 0) {
    out[0] = '0';
    out[1] = 0;
    return;
  }
  if (v < 0) {
    out[m++] = '-';
    v = -v;
  }
  while (v > 0 && n < 10) {
    tmp[n++] = '0' + v % 10;
    v /= 10;
  }
  while (n > 0)
    out[m++] = tmp[--n];
  out[m] = 0;
}

static void
hexdump(const char *tag, const uchar *p, int n)
{
  static const char hex[] = "0123456789abcdef";
  char hexbuf[80];
  char num[12];
  int h = 0;

  for (int i = 0; i < n && i < 24; i++) {
    hexbuf[h++] = hex[p[i] >> 4];
    hexbuf[h++] = hex[p[i] & 15];
  }
  if (n > 24) {
    hexbuf[h++] = '.';
    hexbuf[h++] = '.';
    hexbuf[h++] = '.';
  }
  hexbuf[h] = 0;
  numstr(n, num);
  say(tag, " (", num, " bytes): ", hexbuf, "\n");
}

// AEAD helpers: c = MAC || ciphertext (16 + n bytes).
static int
seal(uchar *c, const uchar *m, int n, const uchar nonce[24], const uchar key[32])
{
  uchar mm[32 + MAXMSG];
  uchar cc[16 + MAXMSG + 16];

  if (n < 0 || n > MAXMSG)
    return -1;
  memset(mm, 0, 32);
  memcpy(mm + 32, m, n);
  if (crypto_secretbox(cc, mm, 32 + n, nonce, key) != 0)
    return -1;
  memcpy(c, cc + 16, 16 + n);
  secure_zero(mm, sizeof(mm));
  return 16 + n;
}

static int
unseal(uchar *m, int *mlen, const uchar *c, int n, const uchar nonce[24],
       const uchar key[32])
{
  uchar cc[16 + MAXMSG + 16];
  uchar mm[32 + MAXMSG];

  if (n < 16 || n > 16 + MAXMSG)
    return -1;
  memset(cc, 0, 16);
  memcpy(cc + 16, c, n);
  if (crypto_secretbox_open(mm, cc, 16 + n, nonce, key) != 0)
    return -1;
  *mlen = n - 16;
  memcpy(m, mm + 32, *mlen);
  secure_zero(mm, sizeof(mm));
  return 0;
}

static void
nonce_for(uchar n[24], uint64 seq)
{
  memset(n, 0, 24);
  for (int i = 0; i < 8; i++)
    n[23 - i] = seq >> (8 * i);
}

// out = SHA-512(label || secret || tr)[0..31].
static void
derive32(uchar out[32], const char *label, const uchar *secret, int slen,
         const uchar *tr, int trlen)
{
  uchar buf[256];
  uchar full[64];
  int n = 0;

  while (*label && n < (int)sizeof(buf))
    buf[n++] = *label++;
  for (int i = 0; i < slen && n < (int)sizeof(buf); i++)
    buf[n++] = secret[i];
  for (int i = 0; i < trlen && n < (int)sizeof(buf); i++)
    buf[n++] = tr[i];
  crypto_hash_sha512(full, buf, n);
  memcpy(out, full, 32);
  secure_zero(full, sizeof(full));
  secure_zero(buf, sizeof(buf));
}

static int
send_data(int fd, const uchar key[32], uint64 seq, const char *text)
{
  uchar frame[MAXFRAME];
  uchar nonce[24];
  uchar cipher[16 + MAXMSG];
  int clen, tl = strlen(text);

  if (tl > MAXMSG)
    tl = MAXMSG;
  put64(frame, seq);
  nonce_for(nonce, seq);
  clen = seal(cipher, (const uchar *)text, tl, nonce, key);
  if (clen < 0)
    return -1;
  memcpy(frame + 8, cipher, clen);
  return send_frame(fd, frame, 8 + clen);
}

// 0 = verified, -2 = authentication failed, -3 = replay/out-of-order,
// -1 = channel closed.
static int
recv_data(int fd, const uchar key[32], uint64 expected, char *text, int max)
{
  uchar frame[MAXFRAME];
  uchar nonce[24];
  uchar plain[MAXMSG];
  int n = recv_frame(fd, frame, sizeof(frame));
  int plen;
  uint64 seq;

  if (n < 8 + 16)
    return -1;
  seq = get64(frame);
  if (seq != expected)
    return -3;
  nonce_for(nonce, seq);
  if (unseal(plain, &plen, frame + 8, n - 8, nonce, key) < 0)
    return -2;
  if (plen > max - 1)
    plen = max - 1;
  memcpy(text, plain, plen);
  text[plen] = 0;
  secure_zero(plain, sizeof(plain));
  return 0;
}

// Handshake.  rfd/wfd are the inbound/outbound directions of this endpoint.
static int
handshake(int rfd, int wfd, const char *psk, int is_server, uchar k_c2s[32],
          uchar k_s2c[32])
{
  uchar sk[32], pk[32], peer[32], nc[24], ns[24];
  uchar msg[HS_LEN];
  uchar tr[TR_LEN];
  uchar shared[32], base[32], ka[32];
  uchar tag[64], nonce[24], plain[64];
  int n, plen;

  if (rng(sk, 32) != 32)
    return -1;
  crypto_scalarmult_base(pk, sk);

  if (is_server) {
    if (recv_frame(rfd, msg, sizeof(msg)) != HS_LEN || memcmp(msg, "SCP1", 4))
      return -1;
    memcpy(peer, msg + 4, 32);
    memcpy(nc, msg + 36, 24);
    if (rng(ns, 24) != 24)
      return -1;
    memcpy(msg, "SCP1", 4);
    memcpy(msg + 4, pk, 32);
    memcpy(msg + 36, ns, 24);
    if (send_frame(wfd, msg, HS_LEN) < 0)
      return -1;
    memcpy(tr, peer, 32);
    memcpy(tr + 32, nc, 24);
    memcpy(tr + 56, pk, 32);
    memcpy(tr + 88, ns, 24);
  } else {
    if (rng(nc, 24) != 24)
      return -1;
    memcpy(msg, "SCP1", 4);
    memcpy(msg + 4, pk, 32);
    memcpy(msg + 36, nc, 24);
    if (send_frame(wfd, msg, HS_LEN) < 0)
      return -1;
    if (recv_frame(rfd, msg, sizeof(msg)) != HS_LEN || memcmp(msg, "SCP1", 4))
      return -1;
    memcpy(peer, msg + 4, 32);
    memcpy(ns, msg + 36, 24);
    memcpy(tr, pk, 32);
    memcpy(tr + 32, nc, 24);
    memcpy(tr + 56, peer, 32);
    memcpy(tr + 88, ns, 24);
  }

  if (crypto_scalarmult(shared, sk, peer) != 0)
    return -1;
  derive32(base, "SCP1-sess", shared, 32, tr, TR_LEN);
  derive32(k_c2s, "SCP1-c2s", base, 32, 0, 0);
  derive32(k_s2c, "SCP1-s2c", base, 32, 0, 0);
  derive32(ka, "SCP1-auth", (const uchar *)psk, strlen(psk), tr, TR_LEN);

  memset(nonce, 0, 24);
  if (is_server) {
    n = recv_frame(rfd, tag, sizeof(tag));
    if (n < 0 || unseal(plain, &plen, tag, n, nonce, ka) < 0 ||
        plen != 14 || memcmp(plain, "client-confirm", 14) != 0)
      return -1;
    nonce[0] = 1;
    n = seal(tag, (const uchar *)"server-confirm", 14, nonce, ka);
    if (n < 0 || send_frame(wfd, tag, n) < 0)
      return -1;
  } else {
    n = seal(tag, (const uchar *)"client-confirm", 14, nonce, ka);
    if (n < 0 || send_frame(wfd, tag, n) < 0)
      return -1;
    nonce[0] = 1;
    n = recv_frame(rfd, tag, sizeof(tag));
    if (n < 0 || unseal(plain, &plen, tag, n, nonce, ka) < 0 ||
        plen != 14 || memcmp(plain, "server-confirm", 14) != 0)
      return -1;
  }

  secure_zero(sk, sizeof(sk));
  secure_zero(shared, sizeof(shared));
  secure_zero(base, sizeof(base));
  secure_zero(ka, sizeof(ka));
  return 0;
}

static void
run_client(int rfd, int wfd, const char *psk)
{
  uchar c2s[32], s2c[32];
  char ack[MAXMSG];

  if (handshake(rfd, wfd, psk, 0, c2s, s2c) < 0) {
    say("client: handshake failed (bad tag or channel closed)\n", 0, 0, 0, 0,
        0);
    exit(0);
  }
  say("client: handshake OK (X25519 + PSK-authenticated)\n", 0, 0, 0, 0, 0);

  if (send_data(wfd, c2s, 1, "hello from client") < 0 ||
      recv_data(rfd, s2c, 1, ack, sizeof(ack)) != 0) {
    say("client: message 1 not acknowledged\n", 0, 0, 0, 0, 0);
    exit(0);
  }
  say("client: message 1 acknowledged (", ack, ")\n", 0, 0, 0);

  if (send_data(wfd, c2s, 2, "second message") < 0 ||
      recv_data(rfd, s2c, 2, ack, sizeof(ack)) != 0) {
    say("client: message 2 not acknowledged\n", 0, 0, 0, 0, 0);
    exit(0);
  }
  say("client: message 2 acknowledged (", ack, ")\n", 0, 0, 0);

  send_data(wfd, c2s, 3, "close");
  if (recv_data(rfd, s2c, 3, ack, sizeof(ack)) == 0)
    say("client: channel closed cleanly (", ack, ")\n", 0, 0, 0);
  else
    say("client: close not acknowledged\n", 0, 0, 0, 0, 0);
  exit(0);
}

static void
run_server(int rfd, int wfd, const char *psk)
{
  uchar c2s[32], s2c[32];
  char text[MAXMSG];
  uint64 expect = 1;

  if (handshake(rfd, wfd, psk, 1, c2s, s2c) < 0) {
    say("server: handshake failed (authentication error)\n", 0, 0, 0, 0, 0);
    exit(0);
  }
  say("server: handshake OK (X25519 + PSK-authenticated)\n", 0, 0, 0, 0, 0);

  for (;;) {
    char num[12];
    int r = recv_data(rfd, c2s, expect, text, sizeof(text));
    if (r == -2) {
      say("server: AEAD authentication failed (tampered ciphertext)\n", 0, 0, 0,
          0, 0);
      exit(0);
    }
    if (r == -3) {
      numstr((int)expect, num);
      say("server: replay/out-of-order frame rejected (expected seq ", num,
          ")\n", 0, 0, 0);
      exit(0);
    }
    if (r < 0) {
      say("server: channel closed\n", 0, 0, 0, 0, 0);
      exit(0);
    }
    if (strcmp(text, "close") == 0) {
      send_data(wfd, s2c, expect, "bye");
      say("server: closed cleanly\n", 0, 0, 0, 0, 0);
      exit(0);
    }
    numstr((int)expect, num);
    say("server: message ", num, " verified and decrypted: ", text, "\n", 0);
    if (send_data(wfd, s2c, expect, "ack") < 0)
      exit(0);
    expect++;
  }
}

struct middle {
  int mode;
  int c2s_frames;
  uchar saved[MAXFRAME];
  int savedlen;
};

// dir: 1 = client->server, 0 = server->client.
static int
relay(int in, int out, struct middle *m, int dir)
{
  uchar buf[MAXFRAME];
  int n = recv_frame(in, buf, sizeof(buf));

  if (n < 0)
    return -1;
  if (dir)
    m->c2s_frames++;

  if (m->mode == M_EAVESDROP && dir)
    hexdump("middle: on-wire frame", buf, n);

  if (m->mode == M_TAMPER && dir && m->c2s_frames == 2) {
    buf[n - 1] ^= 0x01;
    say("middle: flipped one bit in the client confirmation tag\n", 0, 0, 0, 0,
        0);
  }

  if (m->mode == M_REPLAY && dir) {
    if (m->c2s_frames == 3) {
      memcpy(m->saved, buf, n); // remember the first data frame
      m->savedlen = n;
    } else if (m->c2s_frames == 4) {
      say("middle: replaying the first data frame instead of the second\n", 0,
          0, 0, 0, 0);
      n = m->savedlen;
      memcpy(buf, m->saved, n);
    }
  }

  return send_frame(out, buf, n);
}

static int
parse_mode(const char *s)
{
  if (strcmp(s, "eavesdrop") == 0)
    return M_EAVESDROP;
  if (strcmp(s, "tamper") == 0)
    return M_TAMPER;
  if (strcmp(s, "replay") == 0)
    return M_REPLAY;
  return M_OK;
}

int
main(int argc, char **argv)
{
  int c2m[2], m2s[2], s2m[2], m2c[2];
  const char *psk = argc > 2 ? argv[2] : "demo-preshared-key-42";
  struct middle m;
  int server, client;

  if (argc < 2) {
    say("usage: secchan ok|eavesdrop|tamper|replay [psk]\n", 0, 0, 0, 0, 0);
    exit(1);
  }
  memset(&m, 0, sizeof(m));
  m.mode = parse_mode(argv[1]);

  if (pipe(c2m) < 0 || pipe(m2s) < 0 || pipe(s2m) < 0 || pipe(m2c) < 0 ||
      pipe(print_token) < 0) {
    say("secchan: pipe failed\n", 0, 0, 0, 0, 0);
    exit(1);
  }
  {
    char tok = 1;
    write(print_token[1], &tok, 1); // initial printing token
  }

  if ((server = fork()) == 0) {
    close(c2m[0]);
    close(c2m[1]);
    close(m2s[1]);
    close(s2m[0]);
    close(m2c[0]);
    close(m2c[1]);
    run_server(m2s[0], s2m[1], psk);
    exit(0);
  }
  if ((client = fork()) == 0) {
    close(c2m[0]);
    close(m2s[0]);
    close(m2s[1]);
    close(s2m[0]);
    close(s2m[1]);
    close(m2c[1]);
    run_client(m2c[0], c2m[1], psk);
    exit(0);
  }

  // Middle process: the network.
  close(c2m[1]);
  close(m2s[0]);
  close(s2m[1]);
  close(m2c[0]);
  say("middle: running in ", argv[1], " mode\n", 0, 0, 0);
  for (int i = 0; i < 5; i++) {
    if (relay(c2m[0], m2s[1], &m, 1) < 0)
      break;
    if (relay(s2m[0], m2c[1], &m, 0) < 0)
      break;
  }
  close(c2m[0]);
  close(m2s[1]);
  close(s2m[0]);
  close(m2c[1]);
  wait(0);
  wait(0);
  say("middle: demo complete (mode=", argv[1], ")\n", 0, 0, 0);
  exit(0);
}
