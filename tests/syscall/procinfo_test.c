#include <limits.h>

#include "tests/syscall/syscall_test.h"
#include "kernel/param.h"
#include "kernel/procinfo.h"
#include "kernel/riscv.h"

enum { CHILD_STATUS = 37, STATE_TIMEOUT_TICKS = 30 };

_Static_assert(PROCINFO_MLFQ_UNAVAILABLE == -1, "procinfo unavailable sentinel");

static const struct procinfo read_only = {.pid = -1, .parent_pid = -2};

static const char *
test_bounds(const struct procinfo *expected)
{
  uchar sentinel[_Alignof(struct procinfo)];
  struct procinfo saved_read_only;
  char *base = sbrk(0);
  int lazy_bytes = 2 * sizeof(struct procinfo);
  int cross, last, at_end, partial, readonly, guard, unmapped, high;
  int valid_data, intact;

  if (base == SBRK_ERROR)
    return "read initial user break";
  uint64 boundary = PGROUNDUP((uint64)base) + PGSIZE;
  int eager_bytes = boundary - (uint64)base;
  if (sbrk(eager_bytes) == SBRK_ERROR)
    return "allocate eager heap page";
  if (sbrklazy(lazy_bytes) == SBRK_ERROR) {
    if (sbrk(-eager_bytes) != (char *)boundary || sbrk(0) != base)
      return "restore eager heap allocation";
    return "reserve lazy heap page";
  }

  char *end = (char *)boundary + lazy_bytes;
  struct procinfo *across = (struct procinfo *)(boundary - sizeof(sentinel));
  struct procinfo *last_valid = (struct procinfo *)(end - sizeof(*last_valid));
  // The crossing copy is the first operation to touch the lazy page.
  cross = procinfo(0, across);
  last = procinfo(0, last_valid);
  valid_data = cross == 0 && last == 0 &&
               memcmp(across, expected, sizeof(*expected)) == 0 &&
               memcmp(last_valid, expected, sizeof(*expected)) == 0;

  // The mapped page extends beyond the logical break. An out-of-range
  // request must leave the bytes before the break intact.
  char *partial_bytes = end - sizeof(sentinel);
  memset(sentinel, 0x5a, sizeof(sentinel));
  memmove(partial_bytes, sentinel, sizeof(sentinel));
  partial = procinfo(0, (struct procinfo *)partial_bytes);
  at_end = procinfo(0, (struct procinfo *)end);

  memmove(&saved_read_only, &read_only, sizeof(saved_read_only));
  readonly = procinfo(0, (struct procinfo *)&read_only);
  // exec places the stack guard below the initial break.
  uint64 guard_page = (uint64)base - (USERSTACK + 1) * PGSIZE;
  guard = procinfo(0, (struct procinfo *)guard_page);
  // The page after the heap lies beyond the logical break.
  unmapped = procinfo(0, (struct procinfo *)PGROUNDUP((uint64)end));
  high = procinfo(0, (struct procinfo *)~(uint64)0);
  intact = memcmp(partial_bytes, sentinel, sizeof(sentinel)) == 0 &&
           memcmp(&saved_read_only, &read_only, sizeof(saved_read_only)) == 0;

  if (sbrk(-(eager_bytes + lazy_bytes)) != end || sbrk(0) != base)
    return "restore initial user break";

  printf("procinfo_test: bounds (normal=0 last=%d end=%d partial=%d cross=%d "
         "readonly=%d guard=%d unmapped=%d high=%d)\n",
         last, at_end, partial, cross, readonly, guard, unmapped, high);
  if (!valid_data || !intact || at_end != -1 || partial != -1 || readonly != -1 ||
      guard != -1 || unmapped != -1 || high != -1)
    return "verify user destination bounds and data";
  return 0;
}

static int
live_child_matches(const struct procinfo *info, int pid, int parent)
{
  return info->pid == pid && info->parent_pid == parent &&
         info->mlfq_level == PROCINFO_MLFQ_UNAVAILABLE &&
         info->killed == 0 && info->xstate == 0;
}

static const char *
test_runnable(int parent)
{
  int ready[2], workers[NCPU], started = 0;
  struct procinfo runnable = {0};
  const char *error = 0;

  if (pipe(ready) < 0)
    return "create runnable workers' ready pipe";

  // While the parent is sampling, fewer than NCPU harts can run workers.
  // Scan all workers since each can switch between RUNNING and RUNNABLE.
  for (int i = 0; i < NCPU; i++) {
    int pid = fork();
    if (pid < 0) {
      error = "fork runnable worker";
      break;
    }
    if (pid == 0) {
      close(ready[0]);
      if (write(ready[1], "R", 1) != 1)
        exit(1);
      close(ready[1]);
      for (;;) {
      }
    }
    workers[started++] = pid;
  }
  close(ready[1]);

  for (int i = 0; i < started && !error; i++) {
    char token;
    if (read(ready[0], &token, 1) != 1 || token != 'R')
      error = "receive runnable worker readiness";
  }
  close(ready[0]);

  uint start = uptime();
  while (!error && runnable.pid == 0 &&
         (uint)uptime() - start < STATE_TIMEOUT_TICKS) {
    for (int i = 0; i < started; i++) {
      struct procinfo info;
      if (procinfo(workers[i], &info) < 0 ||
          !live_child_matches(&info, workers[i], parent)) {
        error = "verify runnable worker snapshot fields";
        break;
      }
      if (info.state == PROCINFO_RUNNABLE) {
        runnable = info;
        break;
      }
    }
  }
  if (!error && runnable.pid == 0)
    error = "observe a RUNNABLE worker before the deadline";

  for (int i = 0; i < started; i++)
    if (kill(workers[i]) < 0 && !error)
      error = "stop runnable worker";

  int sampled_worker_reaped = 0;
  for (int i = 0; i < started; i++) {
    int status;
    int reaped = wait(&status);
    if (reaped < 0) {
      if (!error)
        error = "reap runnable worker";
      break;
    }
    if (reaped == runnable.pid)
      sampled_worker_reaped = 1;
    if (status != -1 && !error)
      error = "verify stopped worker's wait status";
  }
  if (!error && !sampled_worker_reaped)
    error = "match sampled worker PID to wait";
  if (error)
    return error;

  printf("procinfo_test: runnable pid=%d parent_pid=%d mlfq_level=%d "
         "killed=%d xstate=%d reaped\n",
         runnable.pid, runnable.parent_pid, runnable.mlfq_level,
         runnable.killed, runnable.xstate);
  return 0;
}

static int
awaitstate(int pid, int state, struct procinfo *info)
{
  uint start = uptime();

  do {
    if (procinfo(pid, info) < 0)
      return -1;
    if (info->state == state)
      return 0;
    pause(1);
  } while ((uint)uptime() - start < STATE_TIMEOUT_TICKS);
  return -1;
}

static const char *
testchild(int parent, int sendkill)
{
  int ready[2], gate[2], pid, status;
  int expected = sendkill ? -1 : CHILD_STATUS;
  char message;
  const char *error = 0;
  struct procinfo info = {0};

  if (pipe(ready) < 0)
    return "create ready pipe";
  if (pipe(gate) < 0) {
    close(ready[0]);
    close(ready[1]);
    return "create gate pipe";
  }
  pid = fork();
  if (pid < 0) {
    close(ready[0]);
    close(ready[1]);
    close(gate[0]);
    close(gate[1]);
    return "fork child";
  }
  if (pid == 0) {
    close(ready[0]);
    close(gate[1]);
    if (write(ready[1], "R", 1) != 1)
      exit(1);
    close(ready[1]);
    if (read(gate[0], &message, 1) != 1 || message != 'G')
      exit(1);
    close(gate[0]);
    exit(CHILD_STATUS);
  }

  close(ready[1]);
  close(gate[0]);
  if (read(ready[0], &message, 1) != 1 || message != 'R')
    error = "receive child readiness";
  close(ready[0]);
  if (error)
    goto reap;

  // The child cannot exit normally until its gate receives a byte.
  if (awaitstate(pid, PROCINFO_SLEEPING, &info) < 0 ||
      !live_child_matches(&info, pid, parent)) {
    error = "verify sleeping child snapshot";
    goto reap;
  }
  if (sendkill ? kill(pid) < 0 : write(gate[1], "G", 1) != 1) {
    error = "release sleeping child";
    goto reap;
  }
  if (awaitstate(pid, PROCINFO_ZOMBIE, &info) < 0 || info.pid != pid ||
      info.parent_pid != parent || info.mlfq_level != PROCINFO_MLFQ_UNAVAILABLE ||
      info.killed != sendkill || info.xstate != expected)
    error = "verify zombie child snapshot";

reap:
  close(gate[1]);
  if (error)
    kill(pid);
  if (wait(&status) != pid)
    return "reap child";
  if (error)
    return error;
  if (status != info.xstate)
    return "compare wait status with queried exit status";
  struct procinfo retired = info;
  if (procinfo(pid, &retired) != -1 || memcmp(&retired, &info, sizeof(info)) != 0)
    return "reject a retired PID without writing a snapshot";

  printf("procinfo_test: zombie pid=%d parent_pid=%d mlfq_level=%d "
         "killed=%d xstate=%d reaped\n",
         info.pid, info.parent_pid, info.mlfq_level, info.killed, info.xstate);
  return 0;
}

int
main(void)
{
  const char *test = "procinfo_test";
  struct procinfo info = {0};
  int pid = getpid();

  if (procinfo(0, &info) != 0 || info.pid != pid || info.state != PROCINFO_RUNNING ||
      info.mlfq_level != PROCINFO_MLFQ_UNAVAILABLE || info.killed != 0 ||
      info.xstate != 0)
    fail(test, "verify caller snapshot");

  struct procinfo rejected = info;
  if (procinfo(-1, &rejected) != -1 || procinfo(INT_MAX, &rejected) != -1 ||
      procinfo(0, 0) != -1 || memcmp(&rejected, &info, sizeof(info)) != 0)
    fail(test, "reject invalid PID or destination without writing a snapshot");

  const char *error = test_bounds(&info);
  if (!error)
    error = test_runnable(pid);
  if (!error)
    error = testchild(pid, 0);
  if (!error)
    error = testchild(pid, 1);
  if (error)
    fail(test, error);

  printf("%s: PASS\n", test);
  exit(0);
}
