#ifndef XV6_PROCINFO_H
#define XV6_PROCINFO_H

#include <stddef.h>

enum procinfo_state {
  PROCINFO_SLEEPING = 1,
  PROCINFO_RUNNABLE,
  PROCINFO_RUNNING,
  PROCINFO_ZOMBIE,
};

struct procinfo {
  int pid;
  int parent_pid;
  int state;
  int mlfq_level;
  int killed;
  int xstate;
};

#define PROCINFO_MLFQ_UNAVAILABLE (-1)

_Static_assert(sizeof(struct procinfo) == 24, "procinfo ABI size");
_Static_assert(offsetof(struct procinfo, pid) == 0, "procinfo ABI pid");
_Static_assert(offsetof(struct procinfo, parent_pid) == 4,
               "procinfo ABI parent_pid");
_Static_assert(offsetof(struct procinfo, state) == 8, "procinfo ABI state");
_Static_assert(offsetof(struct procinfo, mlfq_level) == 12,
               "procinfo ABI mlfq_level");
_Static_assert(offsetof(struct procinfo, killed) == 16, "procinfo ABI killed");
_Static_assert(offsetof(struct procinfo, xstate) == 20, "procinfo ABI xstate");

#endif
