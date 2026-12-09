// Memory-management tool structures shared between kernel and user programs
// (Task 1, item 4: page-table query, shared kernel-data snapshot, superpage).
//
// NOTE: like kernel/stat.h, this header uses bare `uint`/`uint64` and relies
// on the including file having pulled in "types.h" first.

#ifndef __MEMTOOL_H__
#define __MEMTOOL_H__

#include "param.h" // for NPROC

// ---- pteget: page-table-entry attribute query (SYS_pteget) ----
struct pteinfo {
  int valid;      // 1 if va is mapped
  uint64 va;      // page-aligned virtual address queried
  uint64 pa;      // physical address (0 if not mapped)
  uint64 flags;   // raw PTE flags
  int readable;
  int writable;
  int executable;
  int user;       // accessible from user mode (PTE_U)
  int cow;        // copy-on-write page (PTE_COW)
};

// ---- kshare: shared read-only kernel-data snapshot (SYS_kshare) ----
#define KSHARE_MAGIC        0x4B534852UL // "KSHR"
#define KSHARE_VERSION      1
#define KSHARE_TYPE_SYSINFO 0            // system + proc-table snapshot
#define KSHARE_VA           0x30000000UL // fixed user VA of the snapshot page

struct kshare_hdr {
  uint64 magic;
  uint32 version;
  uint32 type;
  uint64 len; // payload bytes (after this header)
  uint64 seq; // snapshot sequence number
};

struct kshare_proc {
  int pid;
  int state; // UNUSED/USED/SLEEPING/RUNNABLE/RUNNING/ZOMBIE
  uint64 sz;
  char name[16];
};

// KSHARE_TYPE_SYSINFO payload.
struct kshare_sysinfo {
  uint64 ncpu;
  uint64 nproc;                  // number of process slots currently in use
  uint64 ticks;                  // global tick counter
  struct kshare_proc procs[NPROC];
};

#endif // __MEMTOOL_H__
