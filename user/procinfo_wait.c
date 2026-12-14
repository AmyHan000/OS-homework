// Task 1 test helper: the xv6 shell discards a child's exit status, so this
// trusted wrapper forks /procinfo_test, waits, and reports the reaped status.
// It is a normal UPROGS member so it also appears in the Task 5 trusted
// executable hash table (exec refuses unsigned binaries).

#include "kernel/types.h"
#include "user/user.h"

int
main(void)
{
  char *argv[] = {"/procinfo_test", 0};
  int status;
  int pid = fork();

  if (pid < 0) {
    fprintf(2, "procinfo_wait: fork failed\n");
    exit(1);
  }
  if (pid == 0) {
    exec(argv[0], argv);
    fprintf(2, "procinfo_wait: exec failed\n");
    exit(1);
  }
  if (wait(&status) != pid) {
    fprintf(2, "procinfo_wait: wait failed\n");
    exit(1);
  }
  printf("procinfo_wait: pid=%d status=%d\n", pid, status);
  exit(status);
}
