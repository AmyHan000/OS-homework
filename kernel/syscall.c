#include "types.h"
#include "param.h"
#include "memlayout.h"
#include "riscv.h"
#include "spinlock.h"
#include "proc.h"
#include "syscall.h"
#include "syscall_dispatch.h"
#include "sandbox.h"
#include "defs.h"

// Fetch the uint64 at addr from the current process.
int
fetchaddr(uint64 addr, uint64 *ip)
{
  struct proc *p = myproc();
  if (addr >= p->sz ||
      addr + sizeof(uint64) > p->sz) // both tests needed, in case of overflow
    return -1;
  if (copyin(p->pagetable, p->sz, (char *)ip, addr, sizeof(*ip)) != 0)
    return -1;
  return 0;
}

// Fetch the nul-terminated string at addr from the current process.
// Returns length of string, not including nul, or -1 for error.
int
fetchstr(uint64 addr, char *buf, int max)
{
  struct proc *p = myproc();
  if (copyinstr(p->pagetable, p->sz, buf, addr, max) < 0)
    return -1;
  return strlen(buf);
}

static uint64
argraw(int n)
{
  struct proc *p = myproc();
  switch (n) {
  case 0:
    return p->trapframe->a0;
  case 1:
    return p->trapframe->a1;
  case 2:
    return p->trapframe->a2;
  case 3:
    return p->trapframe->a3;
  case 4:
    return p->trapframe->a4;
  case 5:
    return p->trapframe->a5;
  }
  panic("argraw");
  return -1;
}

// Fetch the nth 32-bit system call argument.
void
argint(int n, int *ip)
{
  *ip = argraw(n);
}

// Retrieve an argument as a pointer.
// Doesn't check for legality, since
// copyin/copyout will do that.
void
argaddr(int n, uint64 *ip)
{
  *ip = argraw(n);
}

// Fetch the nth word-sized system call argument as a null-terminated string.
// Copies into buf, at most max.
// Returns string length if OK (not including nul), -1 if error.
int
argstr(int n, char *buf, int max)
{
  uint64 addr;
  argaddr(n, &addr);
  return fetchstr(addr, buf, max);
}

// Prototypes for the functions that handle system calls.
extern uint64 sys_fork(void);
extern uint64 sys_exit(void);
extern uint64 sys_wait(void);
extern uint64 sys_pipe(void);
extern uint64 sys_read(void);
extern uint64 sys_kill(void);
extern uint64 sys_exec(void);
extern uint64 sys_fstat(void);
extern uint64 sys_chdir(void);
extern uint64 sys_dup(void);
extern uint64 sys_getpid(void);
extern uint64 sys_sbrk(void);
extern uint64 sys_pause(void);
extern uint64 sys_uptime(void);
extern uint64 sys_open(void);
extern uint64 sys_write(void);
extern uint64 sys_mknod(void);
extern uint64 sys_unlink(void);
extern uint64 sys_link(void);
extern uint64 sys_mkdir(void);
extern uint64 sys_close(void);
extern uint64 sys_sync(void);
extern uint64 sys_procinfo(void);

// C's scheduling / allocator query interfaces (numbers 40-44).
extern uint64 sys_setmlfq(void);
extern uint64 sys_getcpuid(void);
extern uint64 sys_getlevel(void);
extern uint64 sys_rwinc(void);
extern uint64 sys_rwget(void);
extern uint64 sys_vmprint(void);
extern uint64 sys_pteget(void);
extern uint64 sys_kshare(void);
extern uint64 sys_kshareunmap(void);
extern uint64 sys_superpage(void);

// D's trap / filesystem interfaces (numbers 48-50).
extern uint64 sys_backtrace(void);
extern uint64 sys_timer(void);
extern uint64 sys_symlink(void);

static uint64 sys_trace(void);
static uint64 sys_sandbox(void);

// Keep the handler and its trace name in the same table entry.
#define SYSCALL(name) [SYS_##name] = {sys_##name, #name}
static const struct syscall_entry syscalls[] = {
  SYSCALL(fork),    SYSCALL(exit),        SYSCALL(wait),
  SYSCALL(pipe),    SYSCALL(read),        SYSCALL(kill),
  SYSCALL(exec),    SYSCALL(fstat),       SYSCALL(chdir),
  SYSCALL(dup),     SYSCALL(getpid),      SYSCALL(sbrk),
  SYSCALL(pause),   SYSCALL(uptime),      SYSCALL(open),
  SYSCALL(write),   SYSCALL(mknod),       SYSCALL(unlink),
  SYSCALL(link),    SYSCALL(mkdir),       SYSCALL(close),
  SYSCALL(sync),    SYSCALL(trace),       SYSCALL(procinfo),
  SYSCALL(sandbox), SYSCALL(vmprint),     SYSCALL(pteget),
  SYSCALL(kshare),  SYSCALL(kshareunmap), SYSCALL(superpage),
  SYSCALL(setmlfq), SYSCALL(getcpuid),    SYSCALL(getlevel),
  SYSCALL(rwinc),   SYSCALL(rwget),       SYSCALL(backtrace),
  SYSCALL(timer),   SYSCALL(symlink),
};
#undef SYSCALL

_Static_assert(NELEM(syscalls) <= 64, "syscall number exceeds mask width");

static uint64
known_syscall_mask(void)
{
  uint64 mask = 0;

  for (int i = 1; i < NELEM(syscalls); i++)
    if (syscalls[i].handler)
      mask |= 1UL << i;
  return mask;
}

static uint64
sys_trace(void)
{
  uint64 mask = argraw(0);
  uint64 known = known_syscall_mask();

  if (mask == ~0UL)
    mask = known;
  if (mask & ~known)
    return -1;
  myproc()->trace_mask = mask;
  return 0;
}

static uint64
sys_sandbox(void)
{
  int mode;
  uint64 mask = argraw(1);
  uint64 known = known_syscall_mask();
  uint64 exit_bit = 1UL << SYS_exit;

  argint(0, &mode);
  if (mask & ~known)
    return -1;
  // Leave exit available so a restricted program can terminate normally.
  if (mode == SANDBOX_ALLOW)
    mask = known & ~mask & ~exit_bit;
  else if (mode != SANDBOX_DENY || (mask & exit_bit))
    return -1;

  // Each call can only remove permissions from its own process.
  myproc()->sandbox_deny_mask |= mask;
  return 0;
}

void
syscall(void)
{
  struct proc *p = myproc();
  uint64 raw_num = p->trapframe->a7;

  if (syscall_number_valid(raw_num, syscalls, NELEM(syscalls))) {
    int num = (int)raw_num;
    uint64 bit = 1UL << num;
    int tracing = (p->trace_mask & bit) != 0;

    if (p->sandbox_deny_mask & bit) {
      p->trapframe->a0 = -1;
      if (tracing)
        printk("[TRACE] pid=%d syscall=%s number=%d return=-1 denied=1\n",
               p->pid, syscalls[num].name, num);
      return;
    }

    // exit switches away permanently, so record it before calling the handler.
    if (tracing && num == SYS_exit)
      printk("[TRACE] pid=%d syscall=%s number=%d return=noreturn\n", p->pid,
             syscalls[num].name, num);
    uint64 result = syscalls[num].handler();
    p->trapframe->a0 = result;
    if (tracing)
      printk("[TRACE] pid=%d syscall=%s number=%d return=%ld\n", p->pid,
             syscalls[num].name, num, result);
  } else {
    printk("%d %s: unknown sys call %lu\n", p->pid, p->name, raw_num);
    p->trapframe->a0 = -1;
  }
}
