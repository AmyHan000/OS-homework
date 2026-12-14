#include "types.h"
#include "riscv.h"
#include "defs.h"

// Task 5: stack-smashing protection for kernel code.
// GCC's -fstack-protector-strong emits references to these two symbols.
uint64 __stack_chk_guard = 0x9e3779b97f4a7c15UL;

void
__stack_chk_fail(void)
{
  panic("stack smashing detected (kernel canary)");
}
