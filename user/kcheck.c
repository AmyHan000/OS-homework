#include "kernel/types.h"
#include "kernel/stat.h"
#include "user/user.h"

int
main(void)
{
  int r = kcheck();

  if (r == 0)
    printf("kcheck: kernel scheduling invariants OK\n");
  else
    printf("kcheck: FAILED (returned %d)\n", r);
  exit(r == 0 ? 0 : 1);
}
