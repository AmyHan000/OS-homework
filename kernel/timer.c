#include "types.h"
#include "param.h"
#include "memlayout.h"
#include "riscv.h"
#include "spinlock.h"
#include "proc.h"
#include "defs.h"

//
// called from the timer-interrupt path in trap.c before yield().
// counts down the current process's timer; p may be 0 (idle).
// short and non-blocking.
//
void
timer_tick(struct proc *p)
{
  if (p == 0 || p->timer_left == 0)
    return;
  p->timer_left--;
  if (p->timer_left == 0) {
    p->timer_expirations++;
    if (p->timer_periodic)
      p->timer_left = p->timer_interval;
  }
}
