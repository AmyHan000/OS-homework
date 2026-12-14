#include "types.h"
#include "param.h"
#include "riscv.h"
#include "defs.h"
#include "crypto.h"

// Task 5: trusted boot.  The kernel measures its own executable image at
// startup and compares it with a SHA-512 digest embedded at build time (the
// Makefile links the kernel a second time after extracting the measured
// range).  A modified image therefore panics before the first user process.
//
// The measured range is [_text_start, _measure_end): .text (including the
// trampoline) plus .rodata, which contains the trusted-executable hash table.
// The expected digest lives in .data, outside the measured range.

extern char _text_start[];
extern char _measure_end[];
extern uchar boot_expected_hash[64];

static void
hexstr(char *out, const uchar *p, int n)
{
  static const char hex[] = "0123456789abcdef";

  for (int i = 0; i < n; i++) {
    out[2 * i] = hex[p[i] >> 4];
    out[2 * i + 1] = hex[p[i] & 15];
  }
  out[2 * n] = 0;
}

void
boot_check(void)
{
  uint64 n = (uint64)_measure_end - (uint64)_text_start;
  uchar h[64];
  char hx[129];

  sha512(_text_start, (int)n, h);
  hexstr(hx, h, 64);

  if (!rust_ct_eq(h, boot_expected_hash, 64)) {
    printk("boot: kernel integrity FAILED (measured sha512=%s)\n", hx);
    panic("kernel image has been modified");
  }
  hx[32] = 0; // print a prefix; the full digest is in the build log
  printk("boot: kernel integrity OK (%ld bytes, sha512=%s...)\n", n, hx);
}

// Called by the Rust safety component on an unrecoverable internal error.
void
rust_panic_hook(void)
{
  panic("panic inside Rust security component");
}
