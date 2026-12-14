#include "types.h"
#include "param.h"
#include "riscv.h"
#include "spinlock.h"
#include "defs.h"

// Task 5: kernel random-byte source, used for encryption salt/nonces and by
// the ported TweetNaCl library (randombytes).  This is a software CSPRNG
// seedable only by boot-time hardware counters; it is adequate for the
// teaching demos but is not a hardware RNG (see the report).

static struct spinlock rng_lock;
static uint64 rng_state;

// Cycle/time counters on the current hart (CSR 0xc00/0xc01).
static uint64
read_cycle(void)
{
  uint64 x;
  asm volatile("csrr %0, 0xc00" : "=r"(x));
  return x;
}

static uint64
read_time(void)
{
  uint64 x;
  asm volatile("csrr %0, 0xc01" : "=r"(x));
  return x;
}

// splitmix64 finalizer, also used to spread the boot entropy.
static uint64
mix64(uint64 x)
{
  x += 0x9e3779b97f4a7c15UL;
  x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9UL;
  x = (x ^ (x >> 27)) * 0x94d049bb133111ebUL;
  return x ^ (x >> 31);
}

// Seed once from CPU-0 boot counters.  Called before other harts start.
void
rng_init(void)
{
  initlock(&rng_lock, "rng");
  uint64 seed = read_cycle() ^ (read_time() << 17) ^ ((uint64)&rng_state << 3);
  rng_state = mix64(seed) | 1;
  for (int i = 0; i < 8; i++)
    rng_state = mix64(rng_state);
}

// Fill buf with n pseudo-random bytes.  xorshift64* under a spinlock so
// concurrent syscalls on different harts never repeat a stream.
void
krandom_bytes(void *buf, int n)
{
  uchar *p = buf;

  acquire(&rng_lock);
  for (int i = 0; i < n; i++) {
    rng_state ^= rng_state >> 12;
    rng_state ^= rng_state << 25;
    rng_state ^= rng_state >> 27;
    p[i] = (uchar)((rng_state * 0x2545F4914F6CDD1DUL) >> 56);
  }
  release(&rng_lock);
}

// TweetNaCl's platform hook (u8 == unsigned char, u64 == unsigned long long).
void
randombytes(unsigned char *p, unsigned long long n)
{
  krandom_bytes(p, (int)n);
}
