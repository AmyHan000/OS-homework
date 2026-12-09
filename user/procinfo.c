#include <limits.h>

#include "kernel/types.h"
#include "kernel/procinfo.h"
#include "user/user.h"
#include "user/parse_uint64.h"

int
main(int argc, char *argv[])
{
  static const char *states[] = {
    [PROCINFO_SLEEPING] = "sleeping",
    [PROCINFO_RUNNABLE] = "runnable",
    [PROCINFO_RUNNING] = "running",
    [PROCINFO_ZOMBIE] = "zombie",
  };
  struct procinfo info;
  uint64 pid = 0;

  if (argc > 2) {
    fprintf(2, "usage: procinfo [pid]\n");
    exit(1);
  }
  if (argc == 2 && (parse_uint64(argv[1], &pid) < 0 || pid > INT_MAX)) {
    fprintf(2, "procinfo: invalid PID %s\n", argv[1]);
    exit(1);
  }
  if (procinfo((int)pid, &info) < 0) {
    fprintf(2, "procinfo: process %d unavailable\n", (int)pid);
    exit(1);
  }
  if (info.state < PROCINFO_SLEEPING || info.state > PROCINFO_ZOMBIE) {
    fprintf(2, "procinfo: unknown process state %d\n", info.state);
    exit(1);
  }

  printf("pid=%d parent_pid=%d state=%s mlfq_level=",
         info.pid, info.parent_pid, states[info.state]);
  if (info.mlfq_level == PROCINFO_MLFQ_UNAVAILABLE)
    printf("unavailable");
  else
    printf("%d", info.mlfq_level);
  printf(" killed=%d xstate=%d\n", info.killed, info.xstate);
  exit(0);
}
