// Scheduler concurrency stress test (task 4).
//
// Run with three CPUs:  make qemu
//
// This is a robustness / correctness check for the per-CPU queues and the
// p->lock -> queue-lock ordering: many children are forked at once, each
// burns a little CPU, sleeps for a few ticks and exits while the others
// keep running on the other cores.  Every child must be reaped, otherwise
// the queue structure lost a process or two CPUs deadlocked.
//
// PASS: "PASS: all 40 children reaped".

#include "kernel/types.h"
#include "user/user.h"

#define ROUNDS 40

int
main(void)
{
  int pid, i, cnt;

  printf("==== scheduler concurrency stress (CPUS=3) ====\n");
  printf("%d children: mass fork + sleep + exit, all must be reaped.\n\n",
         ROUNDS);

  for (i = 0; i < ROUNDS; i++) {
    pid = fork();
    if (pid == 0) {
      // A little CPU work, a short sleep, then exit.
      volatile long s;
      s = 0;
      for (volatile long j = 0; j < 200000; j++)
        s += j;
      if (s == 0x7fffffffffffffffL) // never true; keeps s "used" for newer GCC
        s = 0;
      pause(1 + (getpid() % 3));
      exit(0);
    }
    if (pid < 0) {
      printf("  fork failed at child %d\n", i);
      exit(1);
    }
  }

  cnt = 0;
  for (i = 0; i < ROUNDS; i++) {
    pid = wait(0);
    if (pid < 0)
      break;
    cnt++;
    if ((i + 1) % 10 == 0)
      printf("  %d/%d children reaped\n", i + 1, ROUNDS);
  }

  if (cnt == ROUNDS)
    printf("  PASS: all %d children reaped (no deadlock, no lost process)\n",
           cnt);
  else
    printf("  FAIL: only %d/%d children reaped\n", cnt, ROUNDS);

  exit(0);
}
