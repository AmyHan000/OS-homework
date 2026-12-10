// MLFQ scheduling test (task 4).
//
// Run this with a single CPU:  make qemu CPUS=1
//
// It exercises the multi-level feedback queue implemented by task 2:
//   [1] two CPU-bound processes are demoted Q0 -> Q1 -> Q2, and the
//       periodic boost lifts a queued one back to Q0 about every 100 ticks;
//   [2] under the same load an I/O-bound process keeps its Q0 priority
//       while a CPU-bound process sinks to Q2;
//   [3] when three processes start at Q0/Q1/Q2 with equal work, they
//       finish in priority order Q0, Q1, Q2.
//
// Children never print directly: they send (tag, a, b) records to the
// parent through a pipe and the parent does all printing.  xv6's printf
// issues one write() per byte, so concurrent printers would garble the
// console; letting a single process print keeps the output readable.
//
// getlevel() is a read-only syscall added for task 4; uptime() is used as
// a coarse clock.

#include "kernel/types.h"
#include "user/user.h"

static int pp[2]; // pipe shared by the current test section

// Send one record to the parent.  b == -1 marks "this child is done".
static void
send(int tag, int a, int b)
{
  int r[3];
  r[0] = tag;
  r[1] = a;
  r[2] = b;
  write(pp[1], r, sizeof(r));
}

// Parent side: read and print records until `nend` children report done.
static void
drain(int nend)
{
  static char *nm[5] = {"", "P1", "P2", "cpu", "io"};
  int r[3];
  int ends = 0;

  while (ends < nend) {
    if (read(pp[0], r, sizeof(r)) != (int)sizeof(r))
      break;
    if (r[2] == -1) {
      printf("    %s done\n", nm[r[0]]);
      ends++;
    } else if (r[0] == 4) {
      printf("    io  wake#%d level=%d\n", r[1], r[2]);
    } else {
      printf("    %s t=%d level=%d\n", nm[r[0]], r[1], r[2]);
    }
  }
}

// A chunk of CPU-burning work, well under one clock tick.
static void
work(int n)
{
  volatile long s;
  s = 0;
  for (int k = 0; k < n; k++)
    for (volatile long i = 0; i < 300000; i++)
      s += i;
  if (s == 0x7fffffffffffffffL) // never true; keeps s "used" for newer GCC
    s = 0;
}

int
main(void)
{
  int pid, pidA, pidB;
  int i, start, t = 0, lvl, last;
  int pids[3], order[3], n;

  printf("==== MLFQ scheduling test (run with: make qemu CPUS=1) ====\n\n");

  // -------- [1] time slice, demotion, and periodic boost -------------
  printf("[1] Two CPU-bound processes: both sink 0 -> 1 -> 2, and the\n");
  printf("    periodic boost lifts a queued one back to 0 (~every 100 ticks).\n");
  pipe(pp);
  for (i = 0; i < 2; i++) {
    pid = fork();
    if (pid == 0) {
      close(pp[0]);
      start = uptime();
      last = -1;
      while (uptime() - start < 130) {
        work(1);
        t = uptime() - start;
        lvl = getlevel();
        if (lvl != last) {
          send(1 + i, t, lvl);
          last = lvl;
        }
      }
      send(1 + i, t, -1);
      exit(0);
    }
  }
  close(pp[1]);
  drain(2);
  wait(0);
  wait(0);
  close(pp[0]);

  // -------- [2] I/O-bound keeps Q0, CPU-bound sinks to Q2 -------------
  printf("\n[2] Same load, two behaviours (I/O-bound vs CPU-bound):\n");
  pipe(pp);
  pidA = fork();
  if (pidA == 0) {
    close(pp[0]);
    for (i = 0; i < 40; i++) {
      pause(1);
      if (i % 10 == 9)
        send(4, i + 1, getlevel());
    }
    send(4, 40, -1);
    exit(0);
  }
  pidB = fork();
  if (pidB == 0) {
    close(pp[0]);
    start = uptime();
    last = -1;
    while (uptime() - start < 40) {
      work(1);
      t = uptime() - start;
      lvl = getlevel();
      if (lvl != last) {
        send(3, t, lvl);
        last = lvl;
      }
    }
    send(3, t, -1);
    exit(0);
  }
  close(pp[1]);
  drain(2);
  wait(0);
  wait(0);
  close(pp[0]);

  // -------- [3] finish order follows starting priority ---------------
  printf("\n[3] Equal work, different starting levels -> Q0, Q1, Q2 finish order:\n");
  for (i = 0; i < 3; i++) {
    pid = fork();
    if (pid == 0) {
      setmlfq(i); // place this child at level i (Q0/Q1/Q2)
      work(30);   // equal work for every child
      exit(0);
    }
    pids[i] = pid;
  }
  n = 0;
  while (n < 3) {
    pid = wait(0);
    for (i = 0; i < 3; i++)
      if (pids[i] == pid)
        order[n++] = i;
  }
  printf("    finish order: ");
  for (i = 0; i < 3; i++)
    printf("Q%d%s", order[i], (i < 2) ? " -> " : "\n");

  printf("\n==== mlfqtest done ====\n");
  exit(0);
}
