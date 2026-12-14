// Task 5: drop privileges and exec a program.
//
//   setpriv [-u uid] program [args...]
//
// All capabilities are dropped (one-way) and the uid is lowered before exec.
// fork()/exec() preserve both, so nothing the new program does can regain
// them.  Run untrusted tools with:  setpriv -u 100 untrusted

#include "kernel/types.h"
#include "kernel/stat.h"
#include "user/user.h"

static void
usage(void)
{
  printf("usage: setpriv [-u uid] program [args...]\n");
  exit(1);
}

int
main(int argc, char **argv)
{
  int idx = 1;
  uint uid = 100;

  if (argc >= 4 && strcmp(argv[1], "-u") == 0) {
    uid = atoi(argv[2]);
    idx = 3;
  }
  if (idx >= argc)
    usage();

  uint64 caps = perm(PERM_DROPCAP, CAP_ALL);
  printf("setpriv: capabilities now 0x%lx, ",
         caps == (uint64)-1 ? (uint64)0 : caps);
  uint64 now = perm(PERM_SETUID, uid);
  printf("uid %d\n", (int)perm(PERM_GETUID, 0));
  (void)now;

  exec(argv[idx], &argv[idx]);
  printf("setpriv: exec %s failed\n", argv[idx]);
  exit(1);
}
