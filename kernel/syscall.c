#include "types.h"
#include "param.h"
#include "memlayout.h"
#include "riscv.h"
#include "spinlock.h"
#include "proc.h"
#include "syscall.h"
#include "syscall_dispatch.h"
#include "sandbox.h"
#include "perm.h"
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

// Task 5 security interfaces (numbers 56-63).
extern uint64 sys_kcheck(void);
extern uint64 sys_kcorrupt(void);
extern uint64 sys_encopen(void);
extern uint64 sys_encwrite(void);
extern uint64 sys_encread(void);
extern uint64 sys_isvalid(void);
extern uint64 sys_perm(void);
extern uint64 sys_rng(void);

static uint64 sys_trace(void);
static uint64 sys_sandbox(void);

// Keep the handler and its trace name in the same table entry.
#define SYSCALL(name) [SYS_##name] = {sys_##name, #name}
static const struct syscall_entry syscalls[] = {
  SYSCALL(fork),    SYSCALL(exit),   SYSCALL(wait),   SYSCALL(pipe),
  SYSCALL(read),    SYSCALL(kill),   SYSCALL(exec),   SYSCALL(fstat),
  SYSCALL(chdir),   SYSCALL(dup),    SYSCALL(getpid), SYSCALL(sbrk),
  SYSCALL(pause),   SYSCALL(uptime), SYSCALL(open),   SYSCALL(write),
  SYSCALL(mknod),   SYSCALL(unlink), SYSCALL(link),   SYSCALL(mkdir),
  SYSCALL(close),   SYSCALL(sync),   SYSCALL(trace),  SYSCALL(procinfo),
  SYSCALL(sandbox),
  SYSCALL(vmprint), SYSCALL(pteget), SYSCALL(kshare), SYSCALL(kshareunmap),
  SYSCALL(superpage),
  SYSCALL(setmlfq), SYSCALL(getcpuid), SYSCALL(getlevel), SYSCALL(rwinc),
  SYSCALL(rwget),
  SYSCALL(backtrace), SYSCALL(timer), SYSCALL(symlink),
  SYSCALL(kcheck), SYSCALL(kcorrupt), SYSCALL(encopen), SYSCALL(encwrite),
  SYSCALL(encread), SYSCALL(isvalid), SYSCALL(perm), SYSCALL(rng),
};
#undef SYSCALL

_Static_assert(NELEM(syscalls) <= 64, "syscall number exceeds mask width");

// Task 5: capabilities required to enter each handler.  The decision itself
// is made by the Rust security component (rust_syscall_allowed), which also
// folds in the per-process sandbox deny mask.  Entries not listed are open to
// all processes; perm() deliberately has no capability requirement because it
// can only ever reduce the caller's own privileges.
static const uint64 syscall_required_caps[64] = {
  [SYS_mknod] = CAP_ADMIN,    // create device nodes
  [SYS_procinfo] = CAP_ADMIN, // kernel process-table snapshot
  [SYS_vmprint] = CAP_ADMIN,  // page-table mapping diagram
  [SYS_kshare] = CAP_ADMIN,   // read-only kernel-data snapshot
  [SYS_setmlfq] = CAP_ADMIN,  // scheduler priority is a privileged knob
  [SYS_backtrace] = CAP_ADMIN, // prints kernel code addresses
  [SYS_trace] = CAP_ADMIN,    // tracing can spam the console
  [SYS_kcheck] = CAP_ADMIN,   // kernel invariant check
  [SYS_kcorrupt] = CAP_ADMIN, // fault injection demo
};
_Static_assert(NELEM(syscall_required_caps) == 64,
               "capability table must cover every syscall number");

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

    // Task 5: one policy decision (capabilities + sandbox) implemented by
    // the Rust component.  A denied call never reaches its handler.
    uint64 required = syscall_required_caps[num];
    if (!rust_syscall_allowed(p->caps, required, p->sandbox_deny_mask,
                              (uint64)num)) {
      int by_sandbox = (p->sandbox_deny_mask & bit) != 0;
      if (by_sandbox)
        p->deny_count++;
      p->trapframe->a0 = -1;
      if (tracing)
        printk("[TRACE] pid=%d syscall=%s number=%d return=-1 denied=%s\n",
               p->pid, syscalls[num].name, num,
               by_sandbox ? "sandbox" : "capability");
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
