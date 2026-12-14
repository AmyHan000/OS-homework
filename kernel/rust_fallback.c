#include "types.h"
#include "param.h"
#include "riscv.h"
#include "defs.h"

// Task 5: C fallbacks for the Rust security component.  The default build
// uses kernel/rustsec.a (rust/security); `make RUST=0` links this file
// instead so the kernel builds on machines without a Rust toolchain.  The
// semantics must stay identical; the Rust version remains the deliverable.

int
rust_ct_eq(const uchar *a, const uchar *b, uint64 n)
{
  uchar diff = 0;

  if (a == 0 || b == 0)
    return 0;
  for (uint64 i = 0; i < n; i++)
    diff |= a[i] ^ b[i];
  return diff == 0;
}

void
rust_zeroize(uchar *p, uint64 n)
{
  volatile uchar *q = p;

  if (p == 0)
    return;
  for (uint64 i = 0; i < n; i++)
    q[i] = 0;
}

uint64
rust_safe_copy(uchar *dst, uint64 dstcap, const uchar *src, uint64 srclen)
{
  uint64 len = srclen;

  if (dst == 0 || dstcap == 0)
    return 0;
  if (src == 0)
    len = 0;
  if (len >= dstcap)
    len = dstcap - 1;
  memmove(dst, src, len);
  dst[len] = 0;
  return len;
}

int
rust_syscall_allowed(uint64 caps, uint64 required, uint64 deny_mask, uint64 num)
{
  if (num >= 64)
    return 0;
  if (required != 0 && (caps & required) != required)
    return 0;
  if (deny_mask & (1UL << num))
    return 0;
  return 1;
}
