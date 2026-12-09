// Copy-on-write test (Task 1, item 6).
//
// simple(): parent and child share a page after fork; a write by the child
//           must not change the parent's copy.
// stress(): fork several children over a multi-page buffer and check that
//           every process keeps its own data after everyone writes.

#include "kernel/types.h"
#include "kernel/riscv.h"
#include "user/user.h"

#define PGSIZE        4096
#define NSTRESS_PAGES 24
#define NSTRESS_CHILD 3

static int
simple(void)
{
  char *p;
  int pid;

  p = sbrk(PGSIZE); // eager allocation: a real physical page
  if (p == (char *)-1) {
    printf("cowtest: sbrk failed\n");
    return -1;
  }
  p[0] = 0x11;

  pid = fork();
  if (pid < 0) {
    printf("cowtest: fork failed\n");
    return -1;
  }
  if (pid == 0) {
    p[0] = 0x22; // triggers copy-on-write in the child
    if (p[0] != 0x22) {
      printf("cowtest: child write failed\n");
      exit(1);
    }
    exit(0);
  }

  wait(0);

  if (p[0] != 0x11) {
    printf("cowtest: parent page changed by child (%d)\n", p[0]);
    return -1;
  }
  printf("cowtest: simple isolation OK\n");
  return 0;
}

static int
stress(void)
{
  char *base;
  int i, j, pid;

  base = sbrk(NSTRESS_PAGES * PGSIZE);
  if (base == (char *)-1) {
    printf("cowtest: stress sbrk failed\n");
    return -1;
  }

  // Fill the parent's buffer with a known pattern (values < 128 so they fit
  // in a signed char without wrapping).
  for (i = 0; i < NSTRESS_PAGES; i++)
    base[i * PGSIZE] = 0x40 + (i % 16);

  for (j = 0; j < NSTRESS_CHILD; j++) {
    pid = fork();
    if (pid < 0) {
      printf("cowtest: stress fork failed\n");
      return -1;
    }
    if (pid == 0) {
      // Child overwrites every page with its own value.
      for (i = 0; i < NSTRESS_PAGES; i++)
        base[i * PGSIZE] = 0x50 + j;
      // Verify the child's own writes.
      for (i = 0; i < NSTRESS_PAGES; i++) {
        if (base[i * PGSIZE] != 0x50 + j) {
          printf("cowtest: child %d lost data at page %d\n", j, i);
          exit(1);
        }
      }
      exit(0);
    }
  }

  // Wait for every child, then check the parent still has its pattern.
  for (j = 0; j < NSTRESS_CHILD; j++)
    wait(0);

  for (i = 0; i < NSTRESS_PAGES; i++) {
    if (base[i * PGSIZE] != 0x40 + (i % 16)) {
      printf("cowtest: parent data corrupted at page %d (%d)\n", i,
             base[i * PGSIZE]);
      return -1;
    }
  }
  printf("cowtest: stress isolation OK\n");
  return 0;
}

int
main(int argc, char **argv)
{
  if (simple() < 0 || stress() < 0) {
    printf("cowtest: FAIL\n");
    exit(1);
  }
  printf("cowtest: all tests passed\n");
  exit(0);
}
