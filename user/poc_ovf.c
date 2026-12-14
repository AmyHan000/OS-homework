// Task 5 POC: stack buffer overflow.
//
// The same source is built twice:
//   poc_overflow       -fstack-protector-strong  (canary enabled)
//   poc_overflow_vuln  -fno-stack-protector      (the vulnerable build)
//
// It computes the saved return-address slot from the frame pointer and
// overwrites everything between the 16-byte buffer and that slot with
// filler, then writes the address of win().  On the canary build the guard
// is clobbered first and __stack_chk_fail aborts the process; on the
// vulnerable build the return address is replaced and win() executes.

#include "kernel/types.h"
#include "kernel/stat.h"
#include "user/user.h"

__attribute__((noinline)) static void
win(void)
{
  printf("POC: control flow hijacked -> win() executed\n");
  exit(0);
}

__attribute__((noinline)) static void
vulnerable(void)
{
  volatile char buf[16];
  volatile char *b = buf;
  uint64 fp = (uint64)__builtin_frame_address(0);
  uint64 ra_slot = fp - 8; // saved ra is at fp-8 on riscv64
  int off = (int)(ra_slot - (uint64)buf);

  printf("POC: buf=%p frame=%p -> overwriting %d bytes to reach saved ra\n",
         buf, (void *)fp, off + 8);

  // Classic overflow: no canary means nothing stops the write.
  for (int i = 0; i < off; i++)
    b[i] = 0x41;
  uint64 target = (uint64)win;
  for (int i = 0; i < 8; i++)
    b[off + i] = ((char *)&target)[i];
}

int
main(void)
{
  printf("POC overflow start (%s canary)\n",
#if defined(__SSP__) || defined(__SSP_STRONG__)
         "with"
#else
         "without"
#endif
  );
  vulnerable();
  printf("POC: returned normally, no hijack\n");
  exit(0);
}
