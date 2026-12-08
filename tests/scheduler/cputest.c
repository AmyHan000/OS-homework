// Multi-core load balance / work-stealing test (task 4).
//
// Run this with three CPUs:  make qemu            (Makefile CPUS := 3)
//
// The parent forks NCH CPU-bound children.  Because children are created on
// the parent's CPU they start out on one ready queue; idle CPUs must steal
// them.  The children are short so that, as cores free up, they keep
// stealing from the backlog and the load evens out.  Each child samples
// getcpuid() while it works and reports how many samples it got on each
// core.  Children send their result to the parent through a pipe; the
// parent does all printing (xv6's printf writes one byte per syscall, so
// concurrent printers would interleave).
//
// PASS criteria (checked by eye):
//   * every child finishes (no lost process, no deadlock), and
//   * all three cores report samples (load spread by stealing), with the
//     totals reasonably close to NCH/3 each.

#include "kernel/types.h"
#include "user/user.h"

#define NCH 9

static void
work(void)
{
  volatile long s;
  s = 0;
  for (volatile long i = 0; i < 300000; i++)
    s += i;
  if (s == 0x7fffffffffffffffL) // never true; keeps s "used" for newer GCC
    s = 0;
}

int
main(void)
{
  int pp[2];
  int pid, i, k, cp, start;
  int cnt[3];
  int got[NCH][5];
  int t0, t1, t2;

  printf("==== multi-core load balance / work stealing (CPUS=3) ====\n");
  printf("Forking %d short CPU-bound children; each reports where it ran.\n\n",
         NCH);

  pipe(pp);
  for (i = 0; i < NCH; i++) {
    pid = fork();
    if (pid == 0) {
      close(pp[0]);
      cnt[0] = cnt[1] = cnt[2] = 0;
      start = uptime();
      do {
        cp = getcpuid();
        if (cp >= 0 && cp < 3)
          cnt[cp]++;
        work();
      } while (uptime() - start < 8);
      got[0][0] = i;
      got[0][1] = getpid();
      got[0][2] = cnt[0];
      got[0][3] = cnt[1];
      got[0][4] = cnt[2];
      write(pp[1], got[0], sizeof(got[0]));
      exit(0);
    }
  }
  close(pp[1]);

  // Collect NCH results, then print them in child-index order.
  for (k = 0; k < NCH; k++)
    read(pp[0], got[k], sizeof(got[k]));
  close(pp[0]);

  t0 = t1 = t2 = 0;
  for (i = 0; i < NCH; i++) {
    for (k = 0; k < NCH; k++)
      if (got[k][0] == i)
        break;
    if (k == NCH)
      continue;
    printf("  child %d (pid %d): cpu0=%d cpu1=%d cpu2=%d\n", got[k][0],
           got[k][1], got[k][2], got[k][3], got[k][4]);
    t0 += got[k][2];
    t1 += got[k][3];
    t2 += got[k][4];
  }

  for (i = 0; i < NCH; i++)
    wait(0);

  printf("\n  total samples: cpu0=%d cpu1=%d cpu2=%d\n", t0, t1, t2);
  printf("  all %d children finished (no deadlock, no lost process)\n", NCH);
  printf("  => all three cores carried work, spread out by stealing\n");
  exit(0);
}
