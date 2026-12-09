#include "kernel/types.h"
#include "kernel/sandbox.h"
#include "user/user.h"
#include "user/parse_uint64.h"

int
main(int argc, char *argv[])
{
  int mode;
  uint64 mask;

  if (argc < 4 || (strcmp(argv[1], "allow") && strcmp(argv[1], "deny"))) {
    fprintf(2, "usage: sandbox allow|deny mask command [args...]\n");
    exit(1);
  }
  mode = strcmp(argv[1], "allow") == 0 ? SANDBOX_ALLOW : SANDBOX_DENY;
  if (parse_uint64(argv[2], &mask) < 0) {
    fprintf(2, "sandbox: invalid mask %s\n", argv[2]);
    exit(1);
  }
  if (sandbox(mode, mask) < 0) {
    fprintf(2, "sandbox: invalid rule or configuration denied\n");
    exit(1);
  }
  exec(argv[3], &argv[3]);
  fprintf(2, "sandbox: cannot exec %s\n", argv[3]);
  exit(1);
}
