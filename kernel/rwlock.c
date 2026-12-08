// Reader-writer lock implementation (Task 1, item 7).
//
// A shared counter protected by a read-write lock is exposed through two
// demonstration system calls (SYS_rwinc / SYS_rwget, numbers 43/44).  Writers
// increment the counter; readers observe it.  If writer locking is correct,
// concurrent increments never lose an update, and readers never see the
// counter go backwards.

#include "types.h"
#include "param.h"
#include "memlayout.h"
#include "spinlock.h"
#include "riscv.h"
#include "defs.h"
#include "rwlock.h"

// Demo data protected by a read-write lock, used by rwlocktest.
static struct rwlock demo_rwlock;
static int rw_counter;

void
rw_init(struct rwlock *rw, char *name)
{
  initlock(&rw->lk, name);
  rw->readers = 0;
  rw->writer = 0;
  rw->wwaiting = 0;
}

void
rw_rlock(struct rwlock *rw)
{
  for (;;) {
    acquire(&rw->lk);
    // Admit readers unless a writer holds the lock or is waiting (writer pref.)
    if (!rw->writer && rw->wwaiting == 0) {
      rw->readers++;
      release(&rw->lk);
      return;
    }
    release(&rw->lk);
    // Interrupts are enabled between iterations, so a timer interrupt can
    // preempt us and let the lock holder run: no permanent spin on 1 CPU.
    asm volatile("nop");
  }
}

void
rw_runlock(struct rwlock *rw)
{
  acquire(&rw->lk);
  rw->readers--;
  release(&rw->lk);
}

void
rw_wlock(struct rwlock *rw)
{
  acquire(&rw->lk);
  rw->wwaiting++;
  while (rw->writer || rw->readers > 0) {
    release(&rw->lk);
    asm volatile("nop");
    acquire(&rw->lk);
  }
  rw->wwaiting--;
  rw->writer = 1;
  release(&rw->lk);
}

void
rw_wunlock(struct rwlock *rw)
{
  acquire(&rw->lk);
  rw->writer = 0;
  release(&rw->lk);
}

// Initialize the demo lock (called from main() after procinit).
void
rwlock_init(void)
{
  rw_init(&demo_rwlock, "demo_rw");
  rw_counter = 0;
}

// Writer side: protected increment.  Returns 0.
uint64
sys_rwinc(void)
{
  rw_wlock(&demo_rwlock);
  rw_counter++;
  rw_wunlock(&demo_rwlock);
  return 0;
}

// Reader side: protected read.  Returns the current counter value.
uint64
sys_rwget(void)
{
  int v;
  rw_rlock(&demo_rwlock);
  v = rw_counter;
  rw_runlock(&demo_rwlock);
  return v;
}
