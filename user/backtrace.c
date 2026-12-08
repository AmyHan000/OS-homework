#include "kernel/types.h"
#include "kernel/stat.h"
#include "user/user.h"

static void
leaf(void)
{
  printf("leaf: calling backtrace\n");
  backtrace();
}

static void
middle(void)
{
  leaf();
}

static void
top(void)
{
  middle();
}

int
main(void)
{
  printf("backtrace test start\n");
  top();
  pause(1);
  printf("after pause: calling backtrace\n");
  backtrace();
  printf("backtrace test done\n");
  exit(0);
}
