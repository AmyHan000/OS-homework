// Task 5: user-space randombytes() for the ported TweetNaCl library.
// Backed by the kernel RNG syscall (63), which is gated by CAP_CRYPTO.

#include "kernel/types.h"
#include "user/user.h"

void
randombytes(unsigned char *p, unsigned long long n)
{
  if (n > 256 || rng(p, (int)n) != (int)n) {
    // Fail closed: never continue with predictable key material.
    write(2, "randombytes: rng failed\n", 24);
    exit(1);
  }
}
