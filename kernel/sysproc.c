#include "types.h"
#include "riscv.h"
#include "defs.h"
#include "param.h"
#include "memlayout.h"
#include "spinlock.h"
#include "proc.h"
#include "procinfo.h"
#include "vm.h"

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
