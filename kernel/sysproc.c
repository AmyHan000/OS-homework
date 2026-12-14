#include "types.h"
#include "riscv.h"
#include "defs.h"
#include "param.h"
#include "memlayout.h"
#include "spinlock.h"
#include "proc.h"
#include "procinfo.h"
#include "vm.h"
#include "memtool.h"
#include "perm.h"

// Task 5: on-demand kernel invariant check (returns 0 if healthy, -1 if the
// checker found corrupted scheduling data).  kcorrupt injects a fault so the
// detector can be demonstrated without actually damaging the running system.
uint64
sys_kcheck(void)
{
  int bad = sched_check(0);

  if (bad)
    printk("kcheck: %d invariant violation(s) detected\n", bad);
  return bad ? -1 : 0;
}

uint64
sys_kcorrupt(void)
{
  sched_corrupt_demo();
  return 0;
}

// Task 5: tell user space whether a virtual address is mapped.  The
// hardened printf uses this so a forged %s pointer is reported instead of
// faulting the process.
uint64
sys_isvalid(void)
{
  uint64 va;
  struct proc *p = myproc();

  argaddr(0, &va);
  if (va >= p->sz)
    return 0;
  return walkaddr(p->pagetable, va) != 0;
}

// Task 5: process resource-access permissions.  Operations can only query
// the caller's own credentials or reduce them; there is no path to gain a
// capability or become root again.
uint64
sys_perm(void)
{
  int op;
  uint64 arg;
  struct proc *p = myproc();

  argint(0, &op);
  argaddr(1, &arg);

  switch (op) {
  case PERM_GETUID:
    return p->uid;
  case PERM_GETCAPS:
    return p->caps;
  case PERM_DROPCAP:
    if (arg & ~(uint64)CAP_ALL)
      return -1; // unknown capability bits are not silently accepted
    p->caps &= ~arg;
    return p->caps;
  case PERM_SETUID:
    // Only root may drop to a non-root uid, and uid 0 can never be regained
    // once dropped (this syscall rejects 0 unconditionally).
    if (arg == 0 || p->uid != ROOT_UID)
      return -1;
    p->uid = (uint)arg;
    return p->uid;
  case PERM_GETDENY:
    return p->deny_count;
  case PERM_SETMEMLIMIT:
    p->maxsz = arg; // 0 = unlimited
    return 0;
  case PERM_SETFDLIMIT:
    if (arg == 0 || arg > NOFILE)
      arg = NOFILE;
    p->maxfd = (uint)arg;
    return p->maxfd;
  }
  return -1;
}

// Task 5: fill a user buffer with kernel random bytes (TweetNaCl nonces and
// session keys use this).  Gated by CAP_CRYPTO in the dispatcher.
uint64
sys_rng(void)
{
  uint64 addr;
  int n;
  uchar buf[256];

  argaddr(0, &addr);
  argint(1, &n);
  if (n <= 0 || n > (int)sizeof(buf))
    return -1;
  krandom_bytes(buf, n);
  if (copyout(myproc()->pagetable, myproc()->sz, addr, (char *)buf, n) < 0)
    return -1;
  return n;
}

uint64
sys_exit(void)
{
  int n;
  argint(0, &n);
  kexit(n);
  return 0; // not reached
}

uint64
sys_getpid(void)
{
  return myproc()->pid;
}

uint64
sys_fork(void)
{
  return kfork();
}

uint64
sys_wait(void)
{
  uint64 p;
  argaddr(0, &p);
  return kwait(p);
}

uint64
sys_sbrk(void)
{
  uint64 addr;
  int t;
  int n;

  argint(0, &n);
  argint(1, &t);
  addr = myproc()->sz;

  if (t == SBRK_EAGER || n < 0) {
    if (growproc(n) < 0) {
      return -1;
    }
  } else {
    // Lazily allocate memory for this process: increase its memory
    // size but don't allocate memory. If the processes uses the
    // memory, vmfault() will allocate it.
    if (addr + n < addr)
      return -1;
    if (addr + n > TRAPFRAME)
      return -1;
    myproc()->sz += n;
  }
  return addr;
}

uint64
sys_pause(void)
{
  int n;
  uint ticks0;

  argint(0, &n);
  if (n < 0)
    n = 0;
  acquire(&tickslock);
  ticks0 = ticks;
  while (ticks - ticks0 < n) {
    if (killed(myproc())) {
      release(&tickslock);
      return -1;
    }
    sleep_prepare(&ticks);
    release(&tickslock);
    sleep();
    acquire(&tickslock);
  }
  release(&tickslock);
  return 0;
}

uint64
sys_kill(void)
{
  int pid;

  argint(0, &pid);
  return kkill(pid);
}

// return how many clock tick interrupts have occurred
// since start.
uint64
sys_uptime(void)
{
  uint xticks;

  acquire(&tickslock);
  xticks = ticks;
  release(&tickslock);
  return xticks;
}

// MLFQ: set the caller's desired scheduling level (0..2) and yield so the
// change takes effect immediately.  Used by mlfqtest to place a process in a
// specific queue; the scheduler then demotes/boosts it normally.
uint64
sys_setmlfq(void)
{
  int level;
  argint(0, &level);
  if (level < 0 || level > NQUEUE - 1)
    return -1;
  struct proc *p = myproc();
  acquire(&p->lock);
  p->pending_level = level;
  release(&p->lock);
  yield();
  return 0;
}

// Return the id of the CPU the calling process is currently running on.
// Used by user-space tests to observe per-CPU scheduling / work stealing.
uint64
sys_getcpuid(void)
{
  return cpuid();
}

// Return the caller's current MLFQ level (0 = highest priority).
// Used by user-space tests to observe demotion and periodic boost.
uint64
sys_getlevel(void)
{
  struct proc *p = myproc();
  int level;

  acquire(&p->lock);
  level = p->mlfq_level;
  release(&p->lock);
  return level;
}

// A: return a snapshot of a target process's kernel-visible state.
uint64
sys_procinfo(void)
{
  int pid;
  uint64 addr;
  struct procinfo info;
  struct proc *p = myproc();

  argint(0, &pid);
  argaddr(1, &addr);
  if (pid < 0 || addr == 0)
    return -1;
  if (addr >= p->sz || sizeof(info) > p->sz - addr)
    return -1;
  if (pid == 0)
    pid = p->pid;

  memset(&info, 0, sizeof(info));
  if (proc_snapshot(pid, &info) < 0)
    return -1;
  return copyout(p->pagetable, p->sz, addr, (char *)&info, sizeof(info));
}

// D: print the kernel call stack of the calling process.
uint64
sys_backtrace(void)
{
  backtrace();
  return 0;
}

// timer(op, arg)
// op 0: start one-shot with arg ticks
// op 1: start periodic with arg ticks
// op 2: stop
// op 3: return expirations so far
// op 4: return ticks remaining
uint64
sys_timer(void)
{
  int op, arg;
  struct proc *p = myproc();

  argint(0, &op);
  argint(1, &arg);

  switch (op) {
  case 0:
  case 1:
    if (arg <= 0)
      return -1;
    p->timer_interval = arg;
    p->timer_left = arg;
    p->timer_periodic = (op == 1);
    p->timer_expirations = 0;
    return 0;
  case 2:
    p->timer_left = 0;
    p->timer_periodic = 0;
    return 0;
  case 3:
    return p->timer_expirations;
  case 4:
    return p->timer_left;
  default:
    return -1;
  }
}

// ---------------------------------------------------------------------------
// Task 1, item 4 (B): page-table mapping diagram, PTE attribute query,
// shared kernel-data snapshot, and configurable superpages.
// ---------------------------------------------------------------------------

// Dump a page-table mapping diagram. pid < 0 means the calling process,
// otherwise the target process (which must not be RUNNING on another CPU).
uint64
sys_vmprint(void)
{
  int pid;
  argint(0, &pid);

  // pid 0 belongs to UNUSED process slots, which have no page table to print.
  if (pid == 0)
    return -1;

  struct proc *p = myproc();
  if (pid >= 0 && pid != p->pid) {
    p = 0;
    for (struct proc *pp = proc; pp < &proc[NPROC]; pp++) {
      acquire(&pp->lock);
      if (pp->pid == pid) {
        if (pp->state == UNUSED || pp->pagetable == 0) {
          release(&pp->lock);
          return -1;
        }
        p = pp;
        break;
      }
      release(&pp->lock);
    }
    if (p == 0)
      return -1;
    if (p->state == RUNNING) { // unsafe to walk a running remote process
      release(&p->lock);
      return -1;
    }
  } else {
    acquire(&p->lock);
  }

  printk("vmprint: pid=%d name=%s sz=0x%lx\n", p->pid, p->name, p->sz);
  vmprint(p->pagetable);
  release(&p->lock);
  return 0;
}

// Query the attributes of the page-table entry for a virtual address.
uint64
sys_pteget(void)
{
  uint64 va, addr;
  struct pteinfo info;

  argaddr(0, &va);
  argaddr(1, &addr);

  int ok = vmpteget(myproc()->pagetable, va, &info);
  if (copyout(myproc()->pagetable, myproc()->sz, addr, (char *)&info,
              sizeof(info)) < 0)
    return -1;
  return ok; // 0 = mapped, -1 = not mapped (info.valid == 0)
}

// Snapshot sequence number for the shared kernel-data page.
static int kshare_seq = 0;

// Build a read-only snapshot of kernel data (system counters + the proc
// table) and map it into the calling process at KSHARE_VA. Returns the user
// virtual address of the snapshot, or -1 on error.
static uint64
kshare_map(struct proc *p, int type)
{
  if (type != KSHARE_TYPE_SYSINFO)
    return -1;

  kshare_cleanup(p->pagetable); // drop any previous snapshot mapping

  char *page = kalloc();
  if (page == 0)
    return -1;

  struct kshare_hdr *hdr = (struct kshare_hdr *)page;
  struct kshare_sysinfo *info =
    (struct kshare_sysinfo *)(page + sizeof(struct kshare_hdr));

  hdr->magic = KSHARE_MAGIC;
  hdr->version = KSHARE_VERSION;
  hdr->type = KSHARE_TYPE_SYSINFO;
  hdr->len = sizeof(struct kshare_sysinfo);
  hdr->seq = kshare_seq++;

  info->ncpu = NCPU;
  info->nproc = 0;
  acquire(&tickslock);
  info->ticks = ticks;
  release(&tickslock);

  for (int i = 0; i < NPROC; i++) {
    struct proc *pp = &proc[i];
    acquire(&pp->lock);
    if (pp->state != UNUSED) {
      struct kshare_proc *kp = &info->procs[info->nproc++];
      kp->pid = pp->pid;
      kp->state = pp->state;
      kp->sz = pp->sz;
      safestrcpy(kp->name, pp->name, sizeof(kp->name));
    }
    release(&pp->lock);
  }

  // Map read-only (V|R|U, never W) so user space cannot modify kernel data.
  if (mappages(p->pagetable, KSHARE_VA, PGSIZE, (uint64)page, PTE_R | PTE_U) !=
      0) {
    kfree(page);
    return -1;
  }
  return KSHARE_VA;
}

// Remove the shared snapshot page if one is mapped (also called on process
// exit, before the page table is freed, so freewalk() never sees a stray leaf).
void
kshare_cleanup(pagetable_t pagetable)
{
  uvmunmap(pagetable, KSHARE_VA, 1, 1);
}

uint64
sys_kshare(void)
{
  int type;
  argint(0, &type);
  return kshare_map(myproc(), type);
}

uint64
sys_kshareunmap(void)
{
  kshare_cleanup(myproc()->pagetable);
  return 0;
}

// Configure superpages: op 0 = map npages 2MB pages at va, op 1 = unmap.
uint64
sys_superpage(void)
{
  uint64 va;
  int npages, op;
  argaddr(0, &va);
  argint(1, &npages);
  argint(2, &op);

  if (npages < 1 || npages > 8)
    return -1;

  if (op == 0) {
    for (int i = 0; i < npages; i++) {
      uint64 v = va + (uint64)i * SUPERPAGE_SIZE;
      void *pa = kalloc_super();
      if (pa == 0)
        return -1;
      if (superpage_map(myproc()->pagetable, v, (uint64)pa) != 0) {
        kfree_super(pa);
        return -1;
      }
    }
    return 0;
  } else if (op == 1) {
    for (int i = 0; i < npages; i++) {
      uint64 v = va + (uint64)i * SUPERPAGE_SIZE;
      if (superpage_unmap(myproc()->pagetable, v) != 0)
        return -1;
    }
    return 0;
  }
  return -1;
}
