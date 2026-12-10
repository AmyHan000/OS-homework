// A simple reader-writer lock (Task 1, item 7).
//
// Readers may proceed concurrently; a writer needs exclusive access.  It is
// writer-preferring: once a writer is waiting, new readers block, so a steady
// stream of readers cannot starve the writer.  The inner spinlock is held only
// briefly to update the counters, never during the protected section, so the
// critical sections themselves may be long without disabling interrupts.

#ifndef __RWLOCK_H__
#define __RWLOCK_H__

// The including .c file must have included "spinlock.h" first (xv6 style).

struct rwlock {
  struct spinlock lk; // protects the fields below
  int readers;        // number of active readers
  int writer;         // 1 if a writer holds the lock
  int wwaiting;       // number of writers waiting (for writer preference)
};

void rw_init(struct rwlock *rw, char *name);
void rw_rlock(struct rwlock *rw);
void rw_runlock(struct rwlock *rw);
void rw_wlock(struct rwlock *rw);
void rw_wunlock(struct rwlock *rw);

#endif
