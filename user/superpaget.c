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

  // A forged PTE written inside the superpage must never be followed by the
  // kernel. Without the walk() huge-page guard, copyout() would treat the
  // level-1 leaf as a page table and write to the physical page named by this
  // fake entry.
  char *p = sbrk(4096);
  struct pteinfo pi;
  if (p == (char *)-1 || pteget((uint64)p, &pi) < 0 || !pi.valid) {
    printf("superpaget: forged-PTE test setup failed\n");
    exit(1);
  }
  p[0] = 'X';
  p[1] = 'Y';
  // For PROBE_VA = SUPER_VA + 0x1000, the forged PTE sits at SUPER_VA + 8
  // (level-0 index 1 inside the superpage's would-be table page).
  volatile uint64 *slot = (uint64 *)(SUPER_VA + 8);
  *slot = ((pi.pa >> 12) << 10) | 0x17; // V|R|W|U -> physical page of p

  int fds[2];
  if (pipe(fds) < 0 || write(fds[1], "AB", 2) != 2) {
    printf("superpaget: forged-PTE pipe setup failed\n");
    exit(1);
  }
  int n = read(fds[0], (char *)(SUPER_VA + 0x1000), 2);
  if (n != -1 || p[0] != 'X' || p[1] != 'Y') {
    printf("superpaget: forged PTE was followed (n=%d p=%c%c)\n", n, p[0],
           p[1]);
    exit(1);
  }
  printf("superpaget: forged PTE rejected\n");

  // Exiting with a superpage still mapped must be cleaned up, not panic.
  int pid = fork();
  if (pid < 0) {
    printf("superpaget: fork failed\n");
    exit(1);
  }
  if (pid == 0) {
    if (superpage(SUPER_VA + 0x200000UL, 1, 0) < 0)
      exit(1);
    printf("superpaget: child exiting with superpage mapped\n");
    exit(0);
  }
  int status;
  if (wait(&status) != pid || status != 0) {
    printf("superpaget: exit-with-superpage cleanup failed\n");
    exit(1);
  }
  printf("superpaget: exit cleanup ok\n");

  // Unmap the superpage and free its physical page.
  if (superpage(SUPER_VA, 1, 1) < 0) {
    printf("superpaget: superpage unmap failed\n");
    exit(1);
  }
  printf("superpaget: all tests passed\n");
  exit(0);
}
