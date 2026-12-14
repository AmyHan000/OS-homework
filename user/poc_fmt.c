// Task 5 POC: format-string vulnerability.
//
// A program that passes untrusted input directly as a format string lets
// the attacker read stack contents (%lx) and, on libc implementations that
// support it, write memory (%n).  xv6's printf never supported %n, so the
// demonstrated impact is information disclosure and a crash via %s with a
// forged pointer.  After the printf hardening in user/printf.c, %s only
// accepts pointers inside the process image and %n is rejected explicitly.

#include "kernel/types.h"
#include "kernel/stat.h"
#include "user/user.h"

int
main(int argc, char **argv)
{
  if (argc < 2) {
    printf("usage: poc_fmt <format>\n");
    printf("  poc_fmt %%lx.%%lx.%%lx.%%lx   leak stack words\n");
    printf("  poc_fmt %%s                   forged string pointer\n");
    printf("  poc_fmt %%n                   write primitive attempt\n");
    printf("  poc_fmt --badptr              %%s with an unmapped pointer\n");
    exit(1);
  }

  if (strcmp(argv[1], "--badptr") == 0) {
    // Deterministic counterpart to the %s case above: pass an address that is
    // outside the process image.  The hardened printf must report it instead
    // of dereferencing it (which would kill the process).
    printf("POC fmt: hardened %%s with an unmapped pointer\n");
    printf("%s", (char *)0xdeadbe00UL);
    printf("\nPOC fmt: process survived (unmapped pointer rejected)\n");
    exit(0);
  }

  printf("POC fmt: passing user input directly to printf\n");
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wformat-security"
  printf(argv[1]); // the vulnerability: attacker controls the format
#pragma GCC diagnostic pop
  printf("\nPOC fmt: process survived the call\n");
  exit(0);
}
