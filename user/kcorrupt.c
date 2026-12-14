#include "kernel/types.h"
#include "kernel/stat.h"
#include "user/user.h"

// Fault injection: mark the next invariant check as corrupted so the
// detector's reaction can be observed without damaging the live system.
int
main(void)
{
  kcorrupt();
  printf("kcorrupt: fault injected\n");
  int r = kcheck();
  printf("kcheck after injection: %d (expected -1)\n", r);
  r = kcheck();
  printf("kcheck again: %d (expected 0, injection consumed)\n", r);
  exit(0);
}
