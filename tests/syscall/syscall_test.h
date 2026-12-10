#include "kernel/types.h"
#include "user/user.h"

static void
fail(const char *test, const char *check)
{
  fprintf(2, "%s: FAIL (%s)\n", test, check);
  exit(1);
}

// Reserve two characters for the prefix and up to ten for a PID.
static inline void
testpath(char path[13], const char *prefix)
{
  char digits[10];
  int pid = getpid();
  int n = 0;

  do {
    digits[n++] = '0' + pid % 10;
    pid /= 10;
  } while (pid != 0);

  *path++ = prefix[0];
  *path++ = prefix[1];
  while (n > 0)
    *path++ = digits[--n];
  *path = 0;
}
