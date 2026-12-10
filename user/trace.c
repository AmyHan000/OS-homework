#include "kernel/types.h"
#include "user/user.h"
#include "user/parse_uint64.h"

int
main(int argc, char *argv[])
{
  uint64 mask;

  if (argc < 3) {
    fprintf(2, "usage: trace mask|all command [args...]\n");
    exit(1);
  }
  if (strcmp(argv[1], "all") == 0)
    mask = ~0UL;
  else if (parse_uint64(argv[1], &mask) < 0) {
    fprintf(2, "trace: invalid mask %s\n", argv[1]);
    exit(1);
  }
  if (trace(mask) < 0) {
    fprintf(2, "trace: mask selects an unknown syscall\n");
    exit(1);
  }
  exec(argv[2], &argv[2]);
  fprintf(2, "trace: cannot exec %s\n", argv[2]);
  exit(1);
}
