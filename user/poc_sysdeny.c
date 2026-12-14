// Task 5 POC: system-call sandbox.
//
// The integrated OS already carries A's configurable sandbox (task 1 item 3).
// This program shows its security use: deny its own process open() and
// write(), then observe that both calls fail while reads of already-open
// descriptors and exit keep working.

#include "kernel/types.h"
#include "kernel/stat.h"
#include "kernel/fcntl.h"
#include "user/user.h"

#define SANDBOX_DENY 2

int
main(void)
{
  printf("sandbox POC start\n");

  // Monitoring: enable syscall tracing for open(15) and unlink(18) so the
  // kernel logs every attempt, then restrict the same calls below.  The
  // dispatcher prints "[TRACE] ... denied=sandbox" for each blocked call.
  if (trace((1UL << 15) | (1UL << 18)) < 0) {
    printf("sandbox: trace configuration failed\n");
    exit(1);
  }

  // Deny open(15) and unlink(18); keep write(16) so the program can still
  // report its results to the console.
  if (sandbox(SANDBOX_DENY, (1UL << 15) | (1UL << 18)) < 0) {
    printf("sandbox: configuration failed\n");
    exit(1);
  }
  printf("sandbox: open/unlink denied for this process\n");

  int r = open("README", O_RDONLY);
  printf("  open(\"README\") = %d (expected -1)\n", r);
  r = unlink("README");
  printf("  unlink(\"README\") = %d (expected -1)\n", r);
  r = uptime();
  printf("  uptime() = %d (unrestricted syscall still works)\n", r);
  printf("  sandbox denials recorded = %d\n",
         (int)perm(PERM_GETDENY, 0));

  printf("sandbox POC done\n");
  exit(0);
}
