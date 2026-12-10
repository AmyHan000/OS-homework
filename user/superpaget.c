// Memory-tools test: configurable 2MB superpage (map / read-write / unmap).
// Task 1, item 4 (B).
#include "kernel/types.h"
#include "kernel/memtool.h"
#include "user/user.h"

#define SUPER_VA 0x20000000UL // 512MB, 2MB-aligned, free user region

int
main(void)
{
  char *base = (char *)SUPER_VA;

  // Map one 2MB superpage at SUPER_VA.
  if (superpage(SUPER_VA, 1, 0) < 0) {
    printf("superpaget: superpage map failed\n");
    exit(1);
  }

  // Write and read back across the whole 2MB region (512 x 4KB).
  for (int i = 0; i < 512; i++)
    base[i * 4096] = (char)(i & 0xff);
  for (int i = 0; i < 512; i++) {
    if (base[i * 4096] != (char)(i & 0xff)) {
      printf("superpaget: data mismatch at page %d\n", i);
      exit(1);
    }
  }
  printf("superpaget: 2MB superpage read/write OK\n");

  // Unmap the superpage and free its physical page.
  if (superpage(SUPER_VA, 1, 1) < 0) {
    printf("superpaget: superpage unmap failed\n");
    exit(1);
  }
  printf("superpaget: all tests passed\n");
  exit(0);
}
