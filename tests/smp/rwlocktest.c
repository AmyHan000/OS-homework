// Reader-writer lock test.  Writers (rwinc) must be mutually exclusive, so
// concurrent increments must not be lost; readers (rwget) run alongside.
//
//   rwlocktest            # default: 6 writers x 2000, 3 readers
#include "kernel/types.h"
#include "kernel/stat.h"
#include "user/user.h"

#define NW 6
#define NR 3
#define ITERS 2000

int
main()
{
  int base = rwget();
  int start = uptime();

  // Writers: each increments the shared counter ITERS times.
  for (int w = 0; w < NW; w++) {
    int pid = fork();
    if (pid == 0) {
      for (int i = 0; i < ITERS; i++)
        rwinc();
      exit(0);
    }
    if (pid < 0) {
      printf("rwlocktest: fork failed\n");
      exit(1);
    }
  }
  // Readers: keep observing while writers run.
  for (int r = 0; r < NR; r++) {
    int pid = fork();
    if (pid == 0) {
      int last = rwget();
      for (int i = 0; i < ITERS; i++) {
        int v = rwget();
        if (v < last) {
          printf("rwlocktest: counter went backwards! %d -> %d\n", last, v);
          exit(1);
        }
        last = v;
      }
      exit(0);
    }
  }

  int status;
  for (int i = 0; i < NW + NR; i++) {
    wait(&status);
    if (status != 0) {
      printf("rwlocktest: child failed\n");
      exit(1);
    }
  }

  int total = rwget() - base;
  int expect = NW * ITERS;
  int ticks = uptime() - start;
  if (total != expect) {
    printf("rwlocktest: FAIL: counter=%d expected=%d (lost updates)\n",
           total, expect);
    exit(1);
  }
  printf("rwlocktest: OK: %d writers x %d = %d, %d readers, %d ticks\n", NW,
         ITERS, total, NR, ticks);
  exit(0);
}
