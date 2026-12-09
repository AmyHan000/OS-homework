#include "tests/syscall/syscall_test.h"

int
main(void)
{
  int child = fork();
  if (child < 0)
    fail("pid_test", "fork");
  if (child == 0) {
    int first = getpid();
    int second = getpid();
    if (first <= 0 || first != second)
      fail("pid_test", "getpid calls did not return the same positive PID");
    exit(0);
  }

  int status;
  if (wait(&status) != child || status != 0)
    fail("pid_test", "getpid child did not exit successfully");
  printf("pid_test: PASS\n");
  exit(0);
}
