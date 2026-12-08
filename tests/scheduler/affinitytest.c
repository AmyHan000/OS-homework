// Cache-affinity test (task 4).
//
// Run with three CPUs:  make qemu
//
// Three background hogs keep every CPU busy.  A sleeper then repeatedly
// sleeps and wakes up; because wakeup() enqueues it on its last_cpu, it
// should keep waking on the same CPU instead of bouncing between cores.
// We sample getcpuid() right after every wakeup and print the histogram.
//
// PASS criteria (checked by eye): one CPU dominates the sleeper's wakeups,
// i.e. the process shows a strong affinity to a single core.

#include "kernel/types.h"
#include "user/user.h"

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
  int pid, i, c, start;
  int cnt[3];

  printf("==== cache-affinity test (CPUS=3) ====\n");
  printf("Background hogs fill the cpus; a sleeper wakes 40 times.\n");
  printf("With cache affinity it should keep waking on one cpu.\n\n");

  // Background load: three CPU-bound hogs, one per core.
  for (i = 0; i < 3; i++) {
    pid = fork();
    if (pid == 0) {
      start = uptime();
      while (uptime() - start < 45)
        work();
      exit(0);
    }
  }
  pause(2); // let the hogs spread onto the three cores first

  // The sleeper under observation.
  pid = fork();
  if (pid == 0) {
    cnt[0] = cnt[1] = cnt[2] = 0;
    for (i = 0; i < 40; i++) {
      c = getcpuid();
      if (c >= 0 && c < 3)
        cnt[c]++;
      pause(1);
    }
    printf("  sleeper (pid %d) woke on: cpu0=%d cpu1=%d cpu2=%d\n",
           getpid(), cnt[0], cnt[1], cnt[2]);
    exit(0);
  }

  for (i = 0; i < 4; i++)
    wait(0); // sleeper + three hogs

  printf("\n  => the dominant cpu should be far above the others\n");
  printf("==== affinitytest done ====\n");
  exit(0);
}
